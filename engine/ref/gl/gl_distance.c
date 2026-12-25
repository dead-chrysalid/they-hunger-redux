/*
gl_distance.c - what is not drawn because it is too far away

A fallback for frames that want too much of everything: whatever the visibility says, nothing but the map is drawn beyond
rt_draw_distance. Monsters, items, models, sprites and beams of the game are left out by the server, which knows who plays in a scene
(sdk/dlls/draw_distance.cpp); here it is what the server has to send or doesn't know. What is larger than DISTANCE_SIZE vanishes
later, when it looks as small as the others.
*/
#include "gl_local.h"
#if XASH_RAYTRACING
#include "gl_distance.h"
#include "gl_ragdoll.h"

#define DISTANCE_SIZE	128.0f	// as in draw_distance.cpp
#define DISTANCE_BACK	0.95f
#define DISTANCE_FADE	0.85f
#define LAMP_FADE		0.5f	// of rt_light_distance

#define MAX_ENTITIES	8192

static byte	left[MAX_ENTITIES];	// left out in the last frame, by entity

static float Distance_Limit( float size )
{
	return RT_CVAR_TO_FLOAT( rt_draw_distance ) * Q_max( 1.0f, size / DISTANCE_SIZE );
}

static float Distance_ToBox( const vec3_t mins, const vec3_t maxs )
{
	vec3_t	d;
	int	i;

	for( i = 0; i < 3; i++ )
		d[i] = Q_max( 0.0f, Q_max( mins[i] - RI.vieworg[i], RI.vieworg[i] - maxs[i] ));
	return VectorLength( d );
}

float R_DistanceShare( const vec3_t at, float size )
{
	const float	limit = Distance_Limit( size );
	float		share;

	if( limit <= 0.0f ) return 1.0f;
	share = ( limit - VectorDistance( at, RI.vieworg )) / ( limit * ( 1.0f - DISTANCE_FADE ));
	return bound( 0.0f, share, 1.0f );
}

qboolean R_TooFar( const vec3_t mins, const vec3_t maxs )
{
	const float	limit = Distance_Limit( VectorDistance( mins, maxs ));

	return limit > 0.0f && Distance_ToBox( mins, maxs ) > limit;
}

qboolean R_EntityTooFar( cl_entity_t *e )
{
	const qboolean	body = e->index > 0 && e->index < MAX_ENTITIES && !e->player && (( e->curstate.iuser4 == 19780 && e->curstate.iuser3 ) ||
		e->curstate.iuser4 == 19781 || e->curstate.iuser4 == 19782 );
	vec3_t		mins, maxs;
	float		limit;

	if( RT_CVAR_TO_FLOAT( rt_draw_distance ) <= 0.0f || !RI.drawWorld || !e->model ) return false;
	if( !body && e->index > 0 ) return false;
	if( !body || !R_RagdollBounds( e, mins, maxs ))
	{
		VectorAdd( e->origin, e->model->mins, mins );
		VectorAdd( e->origin, e->model->maxs, maxs );
	}
	limit = Distance_Limit( VectorDistance( mins, maxs ));
	if( body && left[e->index] ) limit *= DISTANCE_BACK;
	if( Distance_ToBox( mins, maxs ) <= limit )
	{
		if( body ) left[e->index] = 0;
		return false;
	}
	if( body ) left[e->index] = 1;
	return true;
}

float R_LampShare( const vec3_t at )
{
	const float	limit = RT_CVAR_TO_FLOAT( rt_light_distance );
	float		share;

	if( limit <= 0.0f ) return 1.0f;
	share = 1.0f - ( VectorDistance( at, RI.vieworg ) - limit ) / ( limit * LAMP_FADE );
	return bound( 0.0f, share, 1.0f );
}
#endif
