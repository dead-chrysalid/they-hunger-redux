/*
s_space.h - sounds in a room: two ears, walls in between, echo. Only numbers: nothing here knows the engine
*/
#pragma once
#ifndef S_SPACE_H
#define S_SPACE_H

#define SPACE_RATE		44100
#define SPACE_BLOCK		1024	// samples at once, at most
#define SPACE_HISTORY	96	// samples of a voice that its filters look back
#define SPACE_ECHOES	16	// single echoes from walls
#define SPACE_ECHO_TIME	0.9f	// seconds, the latest of them
#define SPACE_OPEN		20000.0f	// Hz: nothing in the way

// how a sound shall be heard from now on. It gets there within a block
typedef struct
{
	float	gain;
	float	cutoff;		// Hz: treble above it is lost
	float	send;		// loudness in the echo of the room, apart from gain
	float	direction[3];	// forward, right, up. Length 1, or shorter for a sound that is all around
	int	flat;		// has no direction: both ears hear the same
} space_aim_t;

typedef struct
{
	int	active;
	float	gain, coef, send;	// where the last block ended
	float	low[4];		// memory of the low-pass filters
	float	direction[3];
	int	filtered;		// there is a filter from the last block
	int	speakers;		// which way it was
	int	delay[2];
	float	filter[2][48];
	float	pan[2];
	float	past[SPACE_HISTORY];
	float	last[3];		// the last samples of left, right and the echo
} space_voice_t;

typedef struct
{
	float	seconds;		// after the sound
	float	gain;
	float	direction[3];
} space_echo_t;

typedef struct
{
	float	wet;		// loudness of the reverb
	float	decay;		// seconds until it is gone (-60 dB)
	float	bright;		// how much faster treble goes: 1 - the same, 0.2 - five times
	float	size;		// 0 - a cupboard, 1 - a hall
	float	under;		// 1: the ears are under water
	int	numechoes;
	space_echo_t	echoes[SPACE_ECHOES];
} space_room_t;

void Space_Reset( void );
void Space_SetSpeakers( int speakers );	// 1: loudspeakers, 0: headphones

// for each block: Begin, all voices, End
void Space_Begin( int count );
void Space_Start( space_voice_t *v, int middle );	// middle: does not begin at its first sample
void Space_Voice( space_voice_t *v, const space_aim_t *aim, const float *in, int count );
void Space_Flat( space_voice_t *v, const space_aim_t *aim, const float *left, const float *right, int count );
void Space_Cut( space_voice_t *v );		// it ends here, without a click
void Space_SetRoom( const space_room_t *room );
void Space_End( float *left, float *right, int count );	// with the echo

void Space_Limit( float *left, float *right, int count );	// nothing louder than 1

#endif//S_SPACE_H
