// Water interaction: splashes where bullets, bodies, ragdolls and blasts meet the water.
// Bullets and blasts come from the server ("WaterSplash"); things falling in are found here
// by watching each entity cross the surface.

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "parsemsg.h"
#include "pm_defs.h"
#include "weapon_fx.h"
#include "water_fx.h"

#include <math.h>
#include <string.h>
// windows.h clashes with the SDK's HSPRITE
extern "C" __declspec( dllimport ) void *__stdcall GetModuleHandleA( const char *name );
extern "C" __declspec( dllimport ) void *__stdcall GetProcAddress( void *module, const char *name );

namespace
{
const int RD_MARKER = 19780; // ref_gl gl_ragdoll.c: a body the ragdoll owns
const int MAX_TRACKED = 2048;

struct Track
{
	float point[3];
	float time;
	float nextSplash;
	int liquid;
	int messagenum;
	bool valid;
};
Track g_track[MAX_TRACKED];

typedef int ( *RagdollBoneFn )( int entity, int bone, float *origin, float *angles );
RagdollBoneFn g_ragdollBone;
bool g_ragdollLookedUp;

cvar_t *cl_fx_water;

bool Liquid( const float *p )
{
	const int c = gEngfuncs.PM_PointContents( (float *)p, NULL );
	return c == CONTENTS_WATER || c == CONTENTS_SLIME;
}

// the surface between a dry point and a wet one
void FindSurface( const float *dry, const float *wet, float *out )
{
	float a[3], b[3];
	VectorCopy( dry, a );
	VectorCopy( wet, b );
	for( int i = 0; i < 10; ++i )
	{
		float m[3];
		for( int k = 0; k < 3; ++k )
			m[k] = ( a[k] + b[k] ) * 0.5f;
		if( Liquid( m ))
		{
			VectorCopy( m, b );
		}
		else
		{
			VectorCopy( m, a );
		}
	}
	for( int k = 0; k < 3; ++k )
		out[k] = ( a[k] + b[k] ) * 0.5f;
}

bool RagdollPoint( int index, float *out )
{
	if( !g_ragdollLookedUp )
	{
		g_ragdollLookedUp = true;
		void *ref = GetModuleHandleA( "ref_gl.dll" );
		if( ref )
			g_ragdollBone = (RagdollBoneFn)GetProcAddress( ref, "Ragdoll_Bone" );
	}
	return g_ragdollBone && g_ragdollBone( index, 0, out, NULL );
}

int MsgFunc_WaterSplash( const char *name, int size, void *buf )
{
	BEGIN_READ( buf, size );
	float p[3];
	p[0] = READ_COORD();
	p[1] = READ_COORD();
	p[2] = READ_COORD();
	const float strength = READ_BYTE() / 40.0f;
	if( cl_fx_water->value )
	{
		// a shotgun blast: one sound for the pellets
		static float lastSound;
		const float now = gEngfuncs.GetClientTime();
		const bool sound = strength >= 0.6f || now - lastSound > 0.05f || now < lastSound;
		if( sound )
			lastSound = now;
		WeaponFx_WaterSplash( p, strength, sound );
	}
	return 1;
}
}

void WaterFx_Init( void )
{
	cl_fx_water = CVAR_CREATE( "cl_fx_water", "1", FCVAR_ARCHIVE );
	gEngfuncs.pfnHookUserMsg( "WaterSplash", MsgFunc_WaterSplash );
}

void WaterFx_Reset( void )
{
	memset( g_track, 0, sizeof( g_track ));
	g_ragdollLookedUp = false;
	g_ragdollBone = NULL;
}

void WaterFx_Frame( void )
{
	if( !cl_fx_water || !cl_fx_water->value )
		return;
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	if( !local )
		return;
	const float now = gEngfuncs.GetClientTime();
	const int maxClients = gEngfuncs.GetMaxClients();
	for( int i = 1; i < MAX_TRACKED; ++i )
	{
		cl_entity_t *e = gEngfuncs.GetEntityByIndex( i );
		Track &t = g_track[i];
		if( !e || !e->model || e->model->type != mod_studio ||
			( i != local->index && e->curstate.messagenum != local->curstate.messagenum ) ||
			( e->curstate.effects & EF_NODRAW ))
		{
			t.valid = false;
			continue;
		}
		float point[3];
		float weight = 1.0f;
		if( e->curstate.iuser4 == RD_MARKER && e->curstate.iuser3 && RagdollPoint( i, point ))
			weight = 1.0f;
		else
		{
			VectorCopy( e->origin, point );
			const float height = e->curstate.maxs[2] - e->curstate.mins[2];
			if( i <= maxClients )
				point[2] += e->curstate.mins[2] + 8.0f;  // the feet
			else if( height > 0.0f )
				point[2] += e->curstate.mins[2] + height * 0.3f;
			weight = height > 40.0f || i <= maxClients ? 1.0f : 0.35f; // bodies vs small things
		}
		const int liquid = Liquid( point ) ? 1 : 0;
		if( t.valid && now > t.time && now - t.time < 0.5f && liquid != t.liquid && now >= t.nextSplash )
		{
			const float vz = ( point[2] - t.point[2] ) / ( now - t.time );
			const float speed = fabsf( vz );
			// in fast enough: a splash; climbing out quickly: a smaller one
			const float need = liquid ? 120.0f : 220.0f;
			if( speed > need )
			{
				float surface[3];
				if( liquid )
					FindSurface( t.point, point, surface );
				else
					FindSurface( point, t.point, surface );
				float strength = weight * Q_min( 1.6f, speed / 420.0f );
				if( !liquid )
					strength *= 0.5f;
				WeaponFx_WaterSplash( surface, Q_max( 0.25f, strength ), strength > 0.15f );
				t.nextSplash = now + 0.6f;
			}
		}
		VectorCopy( point, t.point );
		t.liquid = liquid;
		t.time = now;
		t.valid = true;
	}
}
