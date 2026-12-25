#ifndef DRAW_DISTANCE_H
#define DRAW_DISTANCE_H

// from SetupVisibility. sky: the eyes are those of an env_sky, for the next pass only
void DrawDistance_Eyes( const Vector &eyes, BOOL sky );

// not to be sent
BOOL DrawDistance_TooFar( edict_t *ent, int e, BOOL sky );

#endif
