/*
frame_log.h - which part of the game a frame spends its time in. See frame_log.c
*/
#ifndef FRAME_LOG_H
#define FRAME_LOG_H

typedef enum
{
	PART_OTHER,		// input, console, waiting for the frame limit
	PART_SERVER,	// physics and thinking of all objects
	PART_SEND,		// what the client gets to know
	PART_CLIENT,	// messages, prediction
	PART_WAIT,		// for the graphics card
	PART_DRAW,		// ref_gl: collecting the frame
	PART_HUD,
	PART_SUBMIT,	// the renderer: uploading, building, handing it to the graphics card
	PART_SOUND,
	PART_SECTIONS
} framepart_t;

extern qboolean	framelog_on;

int FrameLog_Enter( framepart_t part );		// returns the one before, for FrameLog_Leave
void FrameLog_Leave( int before );
void FrameLog_Note( double seconds, const char *what, const char *name );	// something that took long
void FrameLog_Think( double seconds, const char *classname );
void FrameLog_Frame( void );			// a frame begins
void FrameLog_Init( void );

#endif
