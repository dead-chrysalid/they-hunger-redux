/*
s_room.h - what the map does to sounds
*/
#pragma once
#ifndef S_ROOM_H
#define S_ROOM_H

#include "s_space.h"

// between a sound and the ears
typedef struct
{
	qboolean	known;
	float	gain;		// 1: nothing in the way
	float	cutoff;		// Hz
	float	around;		// 0: it comes from where it is, 1: from "corner"
	vec3_t	corner;
	// what the last look said, the values above follow it
	float	wantgain, wantcutoff, wantaround;
	vec3_t	wantcorner;
	double	next;		// time of the next look
} room_path_t;

// what a room_type of an env_sound sounds like
#define ROOM_TYPES		29
typedef struct
{
	qboolean	force;		// from sound.json: this and nothing else
	float	decay, wet, bright;	// times what the map says. Forced: seconds, loudness, 0 to 1
} room_type_t;
extern room_type_t	room_types[ROOM_TYPES];

void Room_Init( void );
void Room_Reset( void );
void Room_ResetTypes( void );
// once in a frame, before the paths
void Room_Frame( float frametime );
// how a sound gets here. source: number of the entity that makes it. gentle: ambience, which may be inside of a wall
void Room_Path( room_path_t *path, const vec3_t source, int entity, qboolean gentle );
const space_room_t *Room_Now( void );

#endif//S_ROOM_H
