/*
crt.h - drawing kit for the old-TV interface

Everything on screen goes through here so it shares one look: text with
RGB misconvergence (red and blue guns a pixel off), a soft phosphor glow and
a faint flicker; plain lines, boxes and arrows; scanlines and tracking noise
laid over whole panels. Sizes are in 1080p design pixels (CrtScale).
*/
#ifndef CL_CRT_H
#define CL_CRT_H

#include "wrect.h"

typedef int HSPRITE;

struct CrtColor
{
	unsigned char r, g, b;
};

extern const CrtColor CRT_WHITE;   // phosphor white, slightly warm
extern const CrtColor CRT_DIM;     // secondary text
extern const CrtColor CRT_FAINT;   // hints
extern const CrtColor CRT_FINE;    // health states
extern const CrtColor CRT_CAUTION;
extern const CrtColor CRT_DANGER;

enum CrtAlign
{
	CRT_LEFT = 0,
	CRT_CENTER,
	CRT_RIGHT
};

enum CrtFont
{
	CRT_FONT_SMALL = 0,   // hints, counts
	CRT_FONT_BODY,        // descriptions
	CRT_FONT_LABEL,       // item names, menu entries
	CRT_FONT_TITLE,       // screen titles
	CRT_FONT_OSD          // VCR on-screen-display numerals (ammo)
};

float CrtTime( void );                 // real time, runs while paused
float CrtScale( void );                // screen height / 1080
int CrtPx( float designPixels );       // design pixels -> screen pixels
int CrtPixel( void );                  // size of one "TV pixel" (hud_text_lines raster)

void CrtBeginFrame( void );            // per-frame jitter, call once per redraw

// text
int CrtTextWidth( int font, const char *text );
int CrtTextHeight( int font );
int CrtText( int font, int x, int y, const char *text, CrtColor color, float alpha = 1.0f,
	int align = CRT_LEFT, float convergence = 1.0f );

// shapes (filled with alpha blend, edges carry a faint colour fringe)
void CrtFill( int x, int y, int w, int h, CrtColor color, float alpha );
void CrtLine( int x0, int y0, int x1, int y1, int thickness, CrtColor color, float alpha );
void CrtBox( int x, int y, int w, int h, int thickness, CrtColor color, float alpha );
enum CrtDirection { CRT_UP, CRT_DOWN, CRT_LEFTWARD, CRT_RIGHTWARD };
void CrtArrow( int cx, int cy, int size, int direction, CrtColor color, float alpha, bool filled = false );

// images (SPR_Load'ed PNG); rc selects a cell of a sheet, NULL = whole image
void CrtImage( HSPRITE sprite, const wrect_t *rc, int x, int y, int w, int h, float alpha,
	CrtColor tint = CrtColor{ 255, 255, 255 } );

// screen treatments
void CrtDim( float alpha );                                  // darken the whole screen
void CrtScanlines( int x, int y, int w, int h, float alpha ); // 1 dark line every 3 px
void CrtTracking( int x, int y, int w, int h, float strength ); // rolling noise band
void CrtVignette( float alpha );

#endif // CL_CRT_H
