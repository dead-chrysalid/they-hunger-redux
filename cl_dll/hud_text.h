/*
hud_text.h - semantic HUD text helpers over the API 10 character callbacks
*/
#ifndef CLDLL_HUD_TEXT_H
#define CLDLL_HUD_TEXT_H

bool HudTextAvailable( unsigned int style );
int HudTextHeight( unsigned int style );
int HudTextCharWidth( unsigned int style, int ch );
int HudTextMeasureString( unsigned int style, const char *text, int *height = NULL );
int HudTextDrawCharacter( unsigned int style, int x, int y, int ch,
	int r, int g, int b, int alpha = 255 );
int HudTextDrawString( unsigned int style, int x, int y, int maxX, const char *text,
	int r, int g, int b, int alpha = 255, bool inlineColors = true );
int HudTextDrawStringReverse( unsigned int style, int x, int y, int minX, const char *text,
	int r, int g, int b, int alpha = 255, bool inlineColors = true );

#endif // CLDLL_HUD_TEXT_H
