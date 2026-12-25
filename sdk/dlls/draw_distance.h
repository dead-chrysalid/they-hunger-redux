#ifndef DRAW_DISTANCE_H
#define DRAW_DISTANCE_H

// from SetupVisibility. sky: the eyes are those of an env_sky, for the next pass only
void DrawDistance_Eyes( const Vector &eyes, BOOL sky );

// how much of an object is left at its distance from the eyes: 0 not to be sent, below 1 a sprite or beam that fades out
float DrawDistance_Share( edict_t *ent, int e, BOOL sky );

#endif
