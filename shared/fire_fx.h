/*
fire_fx.h - what burns, from the client DLL to ref_gl (exported there as Fire_Frame)

The server owns the fire (sdk/dlls/fire.cpp) and tells the client about its cells: places that
burn, or that have burnt, or on which fuel lies. The client hands all of them to the renderer in
every frame. See docs/fire.md.
*/
#ifndef FIRE_FX_H
#define FIRE_FX_H

#define FIRE_FX_MAX_CELLS 640
#define FIRE_FX_MAX_ENTITIES 64

typedef struct fire_fx_cell_s
{
	int	id;		// the same cell has the same number in every frame
	float	origin[3];	// on the surface
	float	normal[3];
	float	radius;		// of the flame, units
	float	height;
	float	burn;		// 0..1: how high the flames are now
	float	smoke;		// 0..1
	float	scorch;		// 0..1: how black the ground is
	float	fuel;		// 0..1: how much liquid lies there
	int	moving;		// it is on something that moves
} fire_fx_cell_t;

typedef struct fire_fx_entity_s
{
	int	entity;
	float	burn;		// 0..1: flames on it
	float	scorch;		// 0..1: how black it is
} fire_fx_entity_t;

typedef void (*Fire_Frame_t)( const fire_fx_cell_t *cells, int numcells, const fire_fx_entity_t *entities, int numentities );
// a small flame that something in the game carries, for this frame only: a rag, a torch
typedef void (*Fire_Flame_t)( const float *origin, float radius, float height, float burn, float light );

#endif
