/*
crt.cpp - drawing kit for the old-TV interface (see crt.h)
*/
#include "hud.h"
#include "cl_util.h"
#include "hud_text.h"
#include "crt.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

const CrtColor CRT_WHITE = { 236, 234, 222 };
const CrtColor CRT_DIM = { 168, 168, 160 };
const CrtColor CRT_FAINT = { 104, 106, 102 };
const CrtColor CRT_FINE = { 88, 232, 84 };
const CrtColor CRT_CAUTION = { 236, 196, 64 };
const CrtColor CRT_DANGER = { 236, 58, 44 };

static float g_crtFlicker = 1.0f;
static int g_crtJitter = 0;
static cvar_t *crt_strength;

float CrtTime( void )
{
	return (float)gEngfuncs.pfnSys_FloatTime();
}

float CrtScale( void )
{
	return ScreenHeight > 0 ? (float)ScreenHeight / 1080.0f : 1.0f;
}

int CrtPx( float designPixels )
{
	const float v = designPixels * CrtScale();
	return (int)( v < 0.0f ? v - 0.5f : v + 0.5f );
}

static float Strength( void )
{
	if( !crt_strength )
		crt_strength = gEngfuncs.pfnRegisterVariable( "hud_crt", "1", FCVAR_ARCHIVE );
	const float s = crt_strength ? crt_strength->value : 1.0f;
	return s < 0.0f ? 0.0f : ( s > 2.0f ? 2.0f : s );
}

// Shapes share the text raster (engine cvar hud_text_lines): positions and
// sizes snap to whole "TV pixels" so lines and boxes have the same coarse edge.
int CrtPixel( void )
{
	static cvar_t *lines;
	if( !lines )
		lines = gEngfuncs.pfnGetCvarPointer( "hud_text_lines" );
	if( !lines || lines->value < 120.0f || ScreenHeight <= 0 )
		return 1;
	return Q_max( 1, (int)( ScreenHeight / lines->value + 0.5f ));
}

static int Snap( int v, int k ) { return v >= 0 ? v / k * k : -(( -v + k - 1 ) / k * k ); }
static int SnapSize( int v, int k ) { return Q_max( k, ( v + k / 2 ) / k * k ); }

static float Hash( float x )
{
	const float s = sinf( x * 12.9898f ) * 43758.5453f;
	return s - floorf( s );
}

void CrtBeginFrame( void )
{
	const float t = CrtTime();
	const float s = Strength();
	// mains hum flicker plus the odd dip
	g_crtFlicker = 1.0f - s * ( 0.035f * ( 0.5f + 0.5f * sinf( t * 2.0f * 3.14159f * 7.3f ))
		+ ( Hash( floorf( t * 12.0f )) > 0.96f ? 0.08f : 0.0f ));
	// one-pixel horizontal jump now and then (sync wobble)
	g_crtJitter = ( s > 0.0f && Hash( floorf( t * 9.0f ) + 3.1f ) > 0.93f ) ? 1 : 0;
}

static unsigned int FontStyle( int font )
{
	switch( font )
	{
	case CRT_FONT_SMALL: return HUD_TEXT_STYLE_SMALL;
	case CRT_FONT_BODY: return HUD_TEXT_STYLE_MEDIUM;
	case CRT_FONT_LABEL: return HUD_TEXT_STYLE_LARGE;
	case CRT_FONT_OSD: return HUD_TEXT_STYLE_XLARGE;
	default: return HUD_TEXT_STYLE_DISPLAY;
	}
}

int CrtTextWidth( int font, const char *text )
{
	if( !text || !*text )
		return 0;
	return HudTextMeasureString( FontStyle( font ), text, NULL );
}

int CrtTextHeight( int font )
{
	return HudTextHeight( FontStyle( font ));
}

static int Byte( float v )
{
	return v <= 0.0f ? 0 : ( v >= 255.0f ? 255 : (int)v );
}

int CrtText( int font, int x, int y, const char *text, CrtColor c, float alpha, int align, float convergence )
{
	if( !text || !*text || alpha <= 0.0f )
		return 0;
	const unsigned int style = FontStyle( font );
	const int width = HudTextMeasureString( style, text, NULL );
	if( align == CRT_CENTER )
		x -= width / 2;
	else if( align == CRT_RIGHT )
		x -= width;
	x += g_crtJitter;

	const float s = Strength();
	const float a = alpha * g_crtFlicker;
	const int maxX = ScreenWidth * 2;
	// the engine's HUD text blends by alpha, not additively: draw the faint
	// misconverged red and blue guns underneath, then the real colour on top
	const int split = s > 0.0f ? Q_max( 1, (int)( CrtPx( 1.6f ) * convergence * s + 0.5f )) : 0;
	const int fullAlpha = Byte( 255.0f * a );
	if( split > 0 )
	{
		const int fringe = Byte( 255.0f * a * 0.55f * Q_min( 1.0f, s ));
		HudTextDrawString( style, x - split, y, maxX, text, Byte( c.r * 0.95f ), 24, 16, fringe, false );
		HudTextDrawString( style, x + split, y, maxX, text, 20, Byte( c.g * 0.45f ), Byte( c.b * 0.95f ), fringe, false );
	}
	HudTextDrawString( style, x, y, maxX, text, c.r, c.g, c.b, fullAlpha, false );
	return width;
}

void CrtFill( int x, int y, int w, int h, CrtColor c, float alpha )
{
	if( w <= 0 || h <= 0 || alpha <= 0.0f )
		return;
	gEngfuncs.pfnFillRGBABlend( x + g_crtJitter, y, w, h, c.r, c.g, c.b, Byte( 255.0f * alpha * g_crtFlicker ));
}

static void FillFringed( int x, int y, int w, int h, CrtColor c, float alpha )
{
	const float s = Strength();
	if( s > 0.0f )
	{
		const int o = Q_max( 1, CrtPx( 1.6f ));
		gEngfuncs.pfnFillRGBABlend( x - o + g_crtJitter, y, w, h, 255, 40, 30, Byte( 255.0f * alpha * 0.30f * s ));
		gEngfuncs.pfnFillRGBABlend( x + o + g_crtJitter, y, w, h, 40, 90, 255, Byte( 255.0f * alpha * 0.30f * s ));
	}
	CrtFill( x, y, w, h, c, alpha );
}

void CrtLine( int x0, int y0, int x1, int y1, int thickness, CrtColor c, float alpha )
{
	const int k = CrtPixel();
	thickness = SnapSize( Q_max( 1, thickness ), k );
	x0 = Snap( x0, k ); y0 = Snap( y0, k ); x1 = Snap( x1, k ); y1 = Snap( y1, k );
	const int dx = x1 - x0, dy = y1 - y0;
	if( dy == 0 )
	{
		FillFringed( Q_min( x0, x1 ), y0 - Snap( thickness / 2, k ), abs( dx ) + k, thickness, c, alpha );
		return;
	}
	if( dx == 0 )
	{
		FillFringed( x0 - Snap( thickness / 2, k ), Q_min( y0, y1 ), thickness, abs( dy ) + k, c, alpha );
		return;
	}
	// stepped in whole TV pixels: one block per cell of the major axis
	const int steps = Q_max( 1, Q_max( abs( dx ), abs( dy )) / k );
	const int half = Snap( thickness / 2, k );
	for( int i = 0; i <= steps; ++i )
	{
		const int x = Snap( x0 + dx * i / steps, k );
		const int y = Snap( y0 + dy * i / steps, k );
		FillFringed( x - half, y - half, thickness, thickness, c, alpha );
	}
}

void CrtBox( int x, int y, int w, int h, int t, CrtColor c, float alpha )
{
	const int k = CrtPixel();
	t = SnapSize( Q_max( 1, t ), k );
	x = Snap( x, k ); y = Snap( y, k ); w = SnapSize( w, k ); h = SnapSize( h, k );
	FillFringed( x, y, w, t, c, alpha );
	FillFringed( x, y + h - t, w, t, c, alpha );
	CrtFill( x, y + t, t, h - 2 * t, c, alpha );
	CrtFill( x + w - t, y + t, t, h - 2 * t, c, alpha );
}

void CrtArrow( int cx, int cy, int size, int direction, CrtColor c, float alpha, bool filled )
{
	// isosceles triangle; size = length of the base
	const int half = size / 2;
	const int depth = size * 6 / 10;
	int ax, ay, bx, by, tx, ty;
	switch( direction )
	{
	case CRT_UP: ax = cx - half; ay = cy + depth / 2; bx = cx + half; by = ay; tx = cx; ty = cy - depth / 2; break;
	case CRT_DOWN: ax = cx - half; ay = cy - depth / 2; bx = cx + half; by = ay; tx = cx; ty = cy + depth / 2; break;
	case CRT_LEFTWARD: ax = cx + depth / 2; ay = cy - half; bx = ax; by = cy + half; tx = cx - depth / 2; ty = cy; break;
	default: ax = cx - depth / 2; ay = cy - half; bx = ax; by = cy + half; tx = cx + depth / 2; ty = cy; break;
	}
	const int t = Q_max( 1, CrtPx( 2.5f ));
	if( filled )
	{
		// rows (or columns) of whole TV pixels from base to tip
		const int k = CrtPixel();
		const bool vertical = direction == CRT_UP || direction == CRT_DOWN;
		for( int i = 0; i <= depth; i += k )
		{
			const int span = Snap( half * ( depth - i ) / Q_max( 1, depth ), k );
			if( vertical )
			{
				const int y = Snap( direction == CRT_UP ? ay - i : ay + i, k );
				CrtFill( Snap( cx, k ) - span, y, span * 2 + k, k, c, alpha );
			}
			else
			{
				const int x = Snap( direction == CRT_LEFTWARD ? ax - i : ax + i, k );
				CrtFill( x, Snap( cy, k ) - span, k, span * 2 + k, c, alpha );
			}
		}
		return;
	}
	CrtLine( ax, ay, bx, by, t, c, alpha );
	CrtLine( ax, ay, tx, ty, t, c, alpha );
	CrtLine( bx, by, tx, ty, t, c, alpha );
}

void CrtImage( HSPRITE sprite, const wrect_t *rc, int x, int y, int w, int h, float alpha, CrtColor tint )
{
	if( !sprite || w <= 0 || h <= 0 || alpha <= 0.0f )
		return;
	SPR_DrawTrans( sprite, 0, x + g_crtJitter, y, w, h, rc, 0, tint.r, tint.g, tint.b,
		Byte( 255.0f * alpha * g_crtFlicker ));
	HUD_ResetRenderState();
}

void CrtDim( float alpha )
{
	gEngfuncs.pfnFillRGBABlend( 0, 0, ScreenWidth, ScreenHeight, 4, 5, 6, Byte( 255.0f * alpha ));
}

void CrtScanlines( int x, int y, int w, int h, float alpha )
{
	const float s = Strength();
	if( s <= 0.0f || alpha <= 0.0f )
		return;
	const int period = Q_max( 2, CrtPx( 3.0f ));
	const int a = Byte( 255.0f * alpha * Q_min( 1.0f, s ));
	// the beam pattern crawls slowly
	const int phase = (int)( CrtTime() * 18.0f ) % period;
	for( int row = y + phase; row < y + h; row += period )
		gEngfuncs.pfnFillRGBABlend( x, row, w, 1, 0, 0, 0, a );
}

void CrtTracking( int x, int y, int w, int h, float strength )
{
	const float s = Strength() * strength;
	if( s <= 0.0f || h <= 0 )
		return;
	const float t = CrtTime();
	// a soft band rolls down every few seconds
	const float cycle = 7.0f;
	const float phase = fmodf( t, cycle ) / cycle;
	const int bandHeight = Q_max( 8, h / 14 );
	const int bandY = y + (int)( phase * ( h + bandHeight * 2 )) - bandHeight;
	const int lines = Q_max( 1, bandHeight / Q_max( 1, CrtPx( 2.0f )));
	for( int i = 0; i < lines; ++i )
	{
		const int ly = bandY + i * bandHeight / lines;
		if( ly < y || ly >= y + h )
			continue;
		const float n = Hash( (float)i * 1.7f + floorf( t * 30.0f ));
		const int a = Byte( 255.0f * s * ( 0.03f + 0.06f * n ));
		const int segment = w / 3 + (int)( n * w * 0.6f );
		const int sx = x + (int)( Hash( n * 9.1f ) * ( w - segment ));
		gEngfuncs.pfnFillRGBABlend( sx, ly, segment, Q_max( 1, CrtPx( 1.5f )), 220, 220, 210, a );
	}
}

void CrtVignette( float alpha )
{
	const float s = Strength();
	if( s <= 0.0f || alpha <= 0.0f )
		return;
	const int steps = 16;
	const int depthX = ScreenWidth / 7, depthY = ScreenHeight / 6;
	for( int i = 0; i < steps; ++i )
	{
		const float k = 1.0f - (float)i / steps;
		const int a = Byte( 255.0f * alpha * s * k * k / steps * 3.0f );
		const int bx = depthX * i / steps, by = depthY * i / steps;
		const int sx = Q_max( 1, depthX / steps ), sy = Q_max( 1, depthY / steps );
		gEngfuncs.pfnFillRGBABlend( bx, 0, sx, ScreenHeight, 0, 0, 0, a );
		gEngfuncs.pfnFillRGBABlend( ScreenWidth - bx - sx, 0, sx, ScreenHeight, 0, 0, 0, a );
		gEngfuncs.pfnFillRGBABlend( 0, by, ScreenWidth, sy, 0, 0, 0, a );
		gEngfuncs.pfnFillRGBABlend( 0, ScreenHeight - by - sy, ScreenWidth, sy, 0, 0, 0, a );
	}
}
