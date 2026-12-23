/*
cinema.cpp - the player sits in an actor of a scene (dlls/cinema.cpp)

The view is worked out from where the actor is drawn in this frame, so that what is around the player
stands still. View angles are relative to the seat and kept within its limits. The renderer is told
about the seat through the cvar rt_shelter: it keeps the rain out.
*/
#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "ref_params.h"
#include "parsemsg.h"
#include "cinema.h"

#include <math.h>

static struct
{
	int entity;
	float eye[3], limits[3], shelter[6];
	float last[3], speed, lastTime, lean, nod;
} seat;

extern vec3_t v_origin, v_angles;

static int MsgFunc_Seat( const char *name, int size, void *buffer )
{
	BEGIN_READ( buffer, size );
	memset( &seat, 0, sizeof( seat ));
	seat.entity = READ_SHORT();
	float *parts[] = { seat.eye, seat.limits, seat.shelter, seat.shelter + 3 };
	for( float *part : parts )
		for( int i = 0; i < 3; ++i ) part[i] = READ_SHORT() / 8.0f;
	char text[160] = "";
	if( seat.entity && seat.shelter[5] > 0 )
		snprintf( text, sizeof( text ), "%d %.1f %.1f %.1f %.1f %.1f", seat.entity, seat.shelter[0], seat.shelter[1], seat.shelter[3], seat.shelter[4], seat.shelter[5] );
	gEngfuncs.Cvar_Set( "rt_shelter", text );
	return 1;
}

void Cinema_HookMessages( void )
{
	gEngfuncs.pfnRegisterVariable( "rt_shelter", "", 0 );
	gEngfuncs.pfnHookUserMsg( "Seat", MsgFunc_Seat );
}

void Cinema_Reset( void )
{
	memset( &seat, 0, sizeof( seat ));
	gEngfuncs.Cvar_Set( "rt_shelter", "" );
}

bool Cinema_Seated( void ) { return seat.entity != 0; }

static void Axes( const float *viewAngles, float *forward, float *left, float *up )
{
	vec3_t a, f, r, u;
	VectorCopy( viewAngles, a );
	AngleVectors( a, f, r, u );
	for( int i = 0; i < 3; ++i ) { forward[i] = f[i]; left[i] = -r[i]; up[i] = u[i]; }
}

void Cinema_View( struct ref_params_s *params )
{
	if( !seat.entity || params->intermission ) return;
	cl_entity_t *car = gEngfuncs.GetEntityByIndex( seat.entity );
	if( !car || !car->model ) return;

	// looking around, but not through one's own neck
	float look[3] = { params->cl_viewangles[0], params->cl_viewangles[1], 0 };
	while( look[1] > 180 ) look[1] -= 360;
	while( look[1] < -180 ) look[1] += 360;
	const float asked[2] = { look[0], look[1] };
	look[1] = fmaxf( -seat.limits[0], fminf( look[1], seat.limits[0] ));
	look[0] = fmaxf( -seat.limits[1], fminf( look[0], seat.limits[2] ));
	if( look[0] != asked[0] || look[1] != asked[1] )
	{
		VectorCopy( look, params->cl_viewangles );
		gEngfuncs.SetViewAngles( look );
	}

	float at[3], turned[3];
	VectorCopy( car->curstate.origin, at );
	turned[0] = -car->curstate.angles[0];	// models count upwards
	turned[1] = car->curstate.angles[1];
	turned[2] = car->curstate.angles[2];
	float f[3], l[3], u[3], rf[3], rl[3], ru[3];
	Axes( turned, f, l, u );

	// the head follows a little late when the car speeds up, slows down or turns
	const float dt = params->time - seat.lastTime;
	if( dt > 0 && dt < 0.2f )
	{
		float d[3];
		VectorSubtract( at, seat.last, d );
		const float speed = DotProduct( d, f ) / dt, blend = fminf( dt * 3.0f, 1.0f );
		const float push = fmaxf( -400.0f, fminf(( speed - seat.speed ) / 0.33f, 400.0f ));
		seat.nod += ( push * 0.0035f - seat.nod ) * blend;
		seat.lean += ( turned[2] * 0.35f - seat.lean ) * blend;
		if( fabsf( speed ) < 4000 ) seat.speed += ( speed - seat.speed ) * blend;
	}
	VectorCopy( at, seat.last );
	seat.lastTime = params->time;

	const float fast = fminf( fabsf( seat.speed ) / 300.0f, 1.0f ), t = params->time;
	const float eye[3] = { seat.eye[0] - seat.nod, seat.eye[1] + seat.lean + 0.10f * fast * sinf( t * 4.3f ),
		seat.eye[2] + fast * ( 0.10f * sinf( t * 9.1f ) + 0.07f * sinf( t * 14.7f + 1 )) };
	look[0] += seat.nod * 0.6f + fast * 0.10f * sinf( t * 7.3f );
	Axes( look, rf, rl, ru );
	float forward[3], left[3], up[3];
	for( int i = 0; i < 3; ++i )
	{
		params->vieworg[i] = at[i] + f[i] * eye[0] + l[i] * eye[1] + u[i] * eye[2];
		forward[i] = f[i] * rf[0] + l[i] * rf[1] + u[i] * rf[2];
		left[i] = f[i] * rl[0] + l[i] * rl[1] + u[i] * rl[2];
		up[i] = f[i] * ru[0] + l[i] * ru[1] + u[i] * ru[2];
	}
	params->viewangles[0] = atan2f( -forward[2], sqrtf( forward[0] * forward[0] + forward[1] * forward[1] )) * 57.29578f;
	params->viewangles[1] = atan2f( forward[1], forward[0] ) * 57.29578f;
	params->viewangles[2] = atan2f( left[2], up[2] ) * 57.29578f;

	gEngfuncs.V_CalcShake();
	gEngfuncs.V_ApplyShake( params->vieworg, params->viewangles, 1.0f );
	if( cl_entity_t *weapon = gEngfuncs.GetViewModel( )) weapon->model = NULL;
	VectorCopy( params->vieworg, v_origin );
	VectorCopy( params->viewangles, v_angles );
}
