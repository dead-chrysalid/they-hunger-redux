// Fire on the client: keeps the places the server tells about, lets flames grow and die down
// smoothly, moves those that burn on doors and crates, plays the sound of the fire, and hands all of
// it to the renderer in every frame. Also the burning rag of the molotov.

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "event_api.h"
#include "parsemsg.h"
#include "pm_defs.h"
#include "com_model.h"
#include "fire_fx.h"
#include "../../shared/fire_fx.h"

#include <math.h>
#include <string.h>
// windows.h clashes with the SDK's HSPRITE
extern "C" __declspec( dllimport ) void *__stdcall GetModuleHandleA( const char *name );
extern "C" __declspec( dllimport ) void *__stdcall GetProcAddress( void *module, const char *name );

namespace
{
const int FFX_SND_STOP = 1 << 5;
const int FFX_SND_CHANGE_VOL = 1 << 6;

struct Place
{
	bool used;
	bool gone;		// the server forgot it: it fades
	int parent;
	float origin[3], normal[3];
	float radius, height, smoke;
	float burn, scorch, fuel;		// what the server says
	float burnNow, scorchNow, fuelNow;	// what is shown
	float world[3], worldNormal[3];
};
Place g_places[FIRE_FX_MAX_CELLS];

struct Body
{
	int entity;
	float burn, scorch, burnNow, scorchNow;
};
Body g_bodies[FIRE_FX_MAX_ENTITIES];

struct Loop
{
	const char *sample;
	bool playing;
	int entity;
	float volume;
	float at[3];
};
Loop g_loops[3] = {
	{ "fire/loop_large.wav", false, 0, 0, { 0, 0, 0 } },	// where it burns most
	{ "fire/loop_small.wav", false, 0, 0, { 0, 0, 0 } },	// another place, nearer
	{ "fire/loop_body.wav", false, 0, 0, { 0, 0, 0 } },	// somebody burns
};

Fire_Frame_t g_frame;
Fire_Flame_t g_flame;
bool g_lookedUp;
float g_lastFrame, g_nextSound, g_resetAt;
cvar_t *cl_fire_volume;

float Clamp( float v, float lo, float hi ) { return v < lo ? lo : ( v > hi ? hi : v ); }

float Toward( float now, float goal, float up, float down )
{
	if( now < goal )
		return Q_min( goal, now + up );
	return Q_max( goal, now - down );
}

int MsgFunc_FireCell( const char *name, int size, void *buf )
{
	BEGIN_READ( buf, size );
	const int what = READ_BYTE();
	if( what == 0 )
	{
		memset( g_places, 0, sizeof( g_places ));
		memset( g_bodies, 0, sizeof( g_bodies ));
		g_resetAt = gEngfuncs.GetClientTime();
		return 1;
	}
	const int index = READ_SHORT();
	if( index < 0 || index >= FIRE_FX_MAX_CELLS )
		return 1;
	Place &p = g_places[index];
	if( what == 2 )
	{
		p.gone = true;
		p.burn = p.scorch = p.fuel = 0.0f;
		return 1;
	}
	float origin[3];
	const int parent = READ_SHORT();
	for( int k = 0; k < 3; ++k )
		origin[k] = READ_COORD();
	// another place with the number of an old one starts anew
	const bool same = p.used && !p.gone && p.parent == parent && fabsf( origin[0] - p.origin[0] ) + fabsf( origin[1] - p.origin[1] ) + fabsf( origin[2] - p.origin[2] ) < 1.0f;
	if( !same )
		memset( &p, 0, sizeof( p ));
	p.used = true;
	p.gone = false;
	p.parent = parent;
	VectorCopy( origin, p.origin );
	for( int k = 0; k < 3; ++k )
		p.normal[k] = READ_CHAR() / 127.0f;
	p.radius = READ_BYTE() / 4.0f;
	p.height = READ_BYTE() / 2.0f;
	p.burn = READ_BYTE() / 255.0f;
	p.smoke = READ_BYTE() / 255.0f;
	p.scorch = READ_BYTE() / 255.0f;
	p.fuel = READ_BYTE() / 255.0f;
	if( !same && gEngfuncs.GetClientTime() - g_resetAt < 1.5f )
	{
		// a game was loaded: it burns already
		p.burnNow = p.burn;
		p.scorchNow = p.scorch;
		p.fuelNow = p.fuel;
	}
	return 1;
}

int MsgFunc_FireEnt( const char *name, int size, void *buf )
{
	BEGIN_READ( buf, size );
	const int entity = READ_SHORT();
	const float burn = READ_BYTE() / 255.0f;
	const float scorch = READ_BYTE() / 255.0f;
	Body *body = NULL;
	for( int i = 0; i < FIRE_FX_MAX_ENTITIES && !body; ++i )
	{
		if( g_bodies[i].entity == entity )
			body = &g_bodies[i];
	}
	for( int i = 0; i < FIRE_FX_MAX_ENTITIES && !body; ++i )
	{
		if( !g_bodies[i].entity )
			body = &g_bodies[i];
	}
	if( !body )
		return 1;
	if( burn == 0.0f && scorch == 0.0f )
	{
		memset( body, 0, sizeof( *body ));
		return 1;
	}
	if( body->entity != entity )
	{
		memset( body, 0, sizeof( *body ));
		body->entity = entity;
		if( gEngfuncs.GetClientTime() - g_resetAt < 1.5f )
		{
			body->burnNow = burn;
			body->scorchNow = scorch;
		}
	}
	body->burn = burn;
	body->scorch = scorch;
	return 1;
}

void LookUp( void )
{
	if( g_lookedUp )
		return;
	g_lookedUp = true;
	if( void *ref = GetModuleHandleA( "ref_gl.dll" ))
	{
		g_frame = (Fire_Frame_t)GetProcAddress( ref, "Fire_Frame" );
		g_flame = (Fire_Flame_t)GetProcAddress( ref, "Fire_Flame" );
	}
}

void Move( Place &p )
{
	cl_entity_t *parent = p.parent > 0 ? gEngfuncs.GetEntityByIndex( p.parent ) : NULL;
	if( !parent )
	{
		VectorCopy( p.origin, p.world );
		VectorCopy( p.normal, p.worldNormal );
		return;
	}
	float f[3], r[3], u[3];
	AngleVectors( parent->angles, f, r, u );
	for( int k = 0; k < 3; ++k )
	{
		p.world[k] = parent->origin[k] + f[k] * p.origin[0] - r[k] * p.origin[1] + u[k] * p.origin[2];
		p.worldNormal[k] = f[k] * p.normal[0] - r[k] * p.normal[1] + u[k] * p.normal[2];
	}
}

void SetLoop( Loop &loop, int entity, const float *at, float volume, float attenuation )
{
	volume = Clamp( volume, 0.0f, 1.0f );
	float moved[3] = { 0, 0, 0 };
	if( at )
		VectorSubtract( at, loop.at, moved );
	const bool elsewhere = loop.playing && ( loop.entity != entity || ( !entity && at && DotProduct( moved, moved ) > 110.0f * 110.0f ));
	if( loop.playing && ( volume < 0.02f || !at || elsewhere ))
	{
		gEngfuncs.pEventAPI->EV_StopSound( loop.entity, CHAN_STATIC, loop.sample );
		loop.playing = false;
	}
	if( volume < 0.02f || !at )
		return;
	float where[3];
	VectorCopy( loop.playing ? loop.at : (float *)at, where );
	if( !loop.playing )
	{
		VectorCopy( at, where );
		gEngfuncs.pEventAPI->EV_PlaySound( entity, where, CHAN_STATIC, loop.sample, volume, attenuation, 0, PITCH_NORM );
		loop.playing = true;
		loop.entity = entity;
		loop.volume = volume;
		VectorCopy( at, loop.at );
	}
	else if( fabsf( loop.volume - volume ) > 0.04f )
	{
		gEngfuncs.pEventAPI->EV_PlaySound( entity, where, CHAN_STATIC, loop.sample, volume, attenuation, FFX_SND_CHANGE_VOL, PITCH_NORM );
		loop.volume = volume;
	}
}

void Sounds( const float *ear )
{
	const float master = cl_fire_volume ? cl_fire_volume->value : 1.0f;
	// the place that would be the loudest with everything that burns around it
	int loudest = -1, second = -1;
	float most = 0.0f, large = 0.0f, small = 0.0f, best = 0.0f;
	for( int round = 0; round < 2; ++round )
	{
		for( int i = 0; i < FIRE_FX_MAX_CELLS; ++i )
		{
			const Place &p = g_places[i];
			if( !p.used || p.burnNow < 0.15f )
				continue;
			float d[3];
			if( round )
			{
				if( loudest < 0 )
					break;
				VectorSubtract( p.world, g_places[loudest].world, d );
				if( DotProduct( d, d ) < 260.0f * 260.0f )
				{
					large += p.burnNow;
					continue;
				}
				small += 0.0f;
			}
			VectorSubtract( p.world, ear, d );
			// what is loud already stays it: no jumping about
			float loud = p.burnNow / ( 80.0f + sqrtf( DotProduct( d, d )));
			const Loop &loop = g_loops[round];
			if( loop.playing )
			{
				VectorSubtract( p.world, loop.at, d );
				if( DotProduct( d, d ) < 48.0f * 48.0f )
					loud *= 1.8f;
			}
			if( !round && loud > most )
			{
				most = loud;
				loudest = i;
			}
			if( round && loud > best )
			{
				best = loud;
				second = i;
			}
		}
	}
	for( int i = 0; second >= 0 && i < FIRE_FX_MAX_CELLS; ++i )
	{
		float d[3];
		if( !g_places[i].used )
			continue;
		VectorSubtract( g_places[i].world, g_places[second].world, d );
		if( DotProduct( d, d ) < 200.0f * 200.0f )
			small += g_places[i].burnNow;
	}
	SetLoop( g_loops[0], 0, loudest >= 0 ? g_places[loudest].world : NULL, master * ( 0.25f + 0.75f * Clamp( large / 14.0f, 0.0f, 1.0f )), ATTN_NORM );
	SetLoop( g_loops[1], 0, second >= 0 ? g_places[second].world : NULL, master * ( 0.3f + 0.6f * Clamp( small / 10.0f, 0.0f, 1.0f )), ATTN_NORM );

	const Body *body = NULL;
	float nearest = 1e12f;
	for( int i = 0; i < FIRE_FX_MAX_ENTITIES; ++i )
	{
		cl_entity_t *e = g_bodies[i].entity && g_bodies[i].burnNow > 0.1f ? gEngfuncs.GetEntityByIndex( g_bodies[i].entity ) : NULL;
		if( !e )
			continue;
		float d[3];
		VectorSubtract( e->origin, ear, d );
		const float square = DotProduct( d, d );
		if( square < nearest )
		{
			nearest = square;
			body = &g_bodies[i];
		}
	}
	cl_entity_t *e = body ? gEngfuncs.GetEntityByIndex( body->entity ) : NULL;
	SetLoop( g_loops[2], e ? body->entity : 0, e ? (float *)e->origin : NULL, body ? master * 0.8f * body->burnNow : 0.0f, ATTN_NORM );
}

bool EndsWith( const model_t *model, const char *suffix )
{
	if( !model )
		return false;
	const size_t length = strlen( model->name ), n = strlen( suffix );
	return length >= n && !strcmp( model->name + length - n, suffix );
}

// The rag of a molotov: in the hand once it is lit (v_molotov.mdl, see sdk/dlls/molotov.cpp), and of
// those that fly.
void Rags( void )
{
	if( !g_flame )
		return;
	cl_entity_t *view = gEngfuncs.GetViewModel();
	if( view && EndsWith( view->model, "/v_molotov.mdl" ))
	{
		const float t = gEngfuncs.GetClientTime() - view->curstate.animtime;
		const int seq = view->curstate.sequence;
		if(( seq == 2 && t > 8.0f / 35.0f ) || ( seq >= 3 && seq <= 5 && t < 7.0f / 30.0f ))
		{
			const float grown = seq == 2 ? Clamp(( t - 8.0f / 35.0f ) * 2.2f, 0.15f, 1.0f ) : 1.0f;
			g_flame( view->attachment[0], 0.9f, 4.4f, grown, 0.05f );
		}
	}
}
}

void FireFx_Entity( struct cl_entity_s *ent )
{
	if( ent->curstate.body != 1 || !EndsWith( ent->model, "/w_molotov.mdl" ))
		return;
	LookUp();
	if( !g_flame )
		return;
	float f[3], r[3], u[3], at[3];
	AngleVectors( ent->angles, f, r, u );
	for( int k = 0; k < 3; ++k )
		at[k] = ent->origin[k] - r[k] * 5.0f + u[k] * 1.4f; // it lies along its y axis
	g_flame( at, 2.6f, 12.0f, 1.0f, 0.35f );
}

void FireFx_Init( void )
{
	cl_fire_volume = CVAR_CREATE( "cl_fire_volume", "1", FCVAR_ARCHIVE );
	gEngfuncs.pfnHookUserMsg( "FireCell", MsgFunc_FireCell );
	gEngfuncs.pfnHookUserMsg( "FireEnt", MsgFunc_FireEnt );
}

void FireFx_Reset( void )
{
	memset( g_places, 0, sizeof( g_places ));
	memset( g_bodies, 0, sizeof( g_bodies ));
	for( int i = 0; i < 3; ++i )
		g_loops[i].playing = false; // the engine drops them with the level
	g_lastFrame = g_nextSound = 0.0f;
}

void FireFx_Frame( void )
{
	static fire_fx_cell_t cells[FIRE_FX_MAX_CELLS];
	static fire_fx_entity_t entities[FIRE_FX_MAX_ENTITIES];

	LookUp();
	const float now = gEngfuncs.GetClientTime();
	const float dt = Clamp( now - g_lastFrame, 0.0f, 0.25f );
	if( now < g_lastFrame - 1.0f )
		g_nextSound = 0.0f;
	g_lastFrame = now;

	int numcells = 0, numentities = 0;
	for( int i = 0; i < FIRE_FX_MAX_CELLS; ++i )
	{
		Place &p = g_places[i];
		if( !p.used )
			continue;
		p.burnNow = Toward( p.burnNow, p.burn, dt * 1.9f, dt * ( p.fuel > 0.0f ? 0.5f : 0.8f ));
		p.scorchNow = Toward( p.scorchNow, p.scorch, dt * 0.35f, dt * 0.8f );
		p.fuelNow = Toward( p.fuelNow, p.fuel, dt * 4.0f, dt * 0.35f );
		if( p.gone && p.burnNow + p.scorchNow + p.fuelNow <= 0.0f )
		{
			p.used = false;
			continue;
		}
		Move( p );
		fire_fx_cell_t &c = cells[numcells++];
		c.id = i;
		VectorCopy( p.world, c.origin );
		VectorCopy( p.worldNormal, c.normal );
		c.radius = p.radius;
		c.height = p.height;
		c.burn = p.burnNow;
		c.smoke = p.smoke;
		c.scorch = p.scorchNow;
		c.fuel = p.fuelNow;
		c.moving = p.parent > 0;
	}
	for( int i = 0; i < FIRE_FX_MAX_ENTITIES; ++i )
	{
		Body &b = g_bodies[i];
		if( !b.entity )
			continue;
		b.burnNow = Toward( b.burnNow, b.burn, dt * 1.6f, dt * 1.0f );
		b.scorchNow = Toward( b.scorchNow, b.scorch, dt * 0.4f, dt * 0.4f );
		fire_fx_entity_t &e = entities[numentities++];
		e.entity = b.entity;
		e.burn = b.burnNow;
		e.scorch = b.scorchNow;
	}
	if( g_frame )
		g_frame( cells, numcells, entities, numentities );
	Rags();

	if( now >= g_nextSound || g_nextSound - now > 1.0f )
	{
		g_nextSound = now + 0.15f;
		if( cl_entity_t *local = gEngfuncs.GetLocalPlayer() )
			Sounds( local->origin );
	}
}
