/*
Crt.h -- old-TV look for the menus: text with RGB misconvergence, plain
geometry, and a tube overlay (scanlines, rolling tracking band, vignette,
static) drawn over every menu frame. Matches cl_dll/crt.* in the SDK.
*/
#ifndef MENU_CRT_H
#define MENU_CRT_H

#include "BaseMenu.h"

#define CRT_COL_WHITE   PackRGBA( 236, 234, 222, 255 )
#define CRT_COL_DIM     PackRGBA( 150, 150, 144, 255 )
#define CRT_COL_FAINT   PackRGBA( 96, 98, 94, 255 )
#define CRT_COL_DISABLED PackRGBA( 70, 70, 68, 255 )
#define CRT_COL_RED     PackRGBA( 214, 48, 38, 255 )

// UI_DrawString with the three guns a pixel apart
int CrtString( HFont font, Point pos, Size size, const char *text, unsigned int color,
	int charH, uint justify, uint flags = 0 );

// geometry (screen pixels)
int CrtPixel( void );                // one "TV pixel" (hud_text_lines raster)
void CrtFillRect( int x, int y, int w, int h, unsigned int color ); // snapped to TV pixels
void CrtTriangle( int cx, int cy, int size, int direction, unsigned int color, bool filled = true );
enum { CRT_TRI_UP, CRT_TRI_DOWN, CRT_TRI_LEFT, CRT_TRI_RIGHT };
void CrtSegmentBar( int x, int y, int w, int h, int segments, float fraction, unsigned int color );

// whole screen
void CrtStatic( float strength );   // dark snow, for screens without a picture
void CrtOverlay( void );            // scanlines + tracking + vignette, call last

// VCR on-screen display corner labels ("PLAY", "PAUSE", tape counter)
void CrtVcrOsd( bool paused );

#endif
