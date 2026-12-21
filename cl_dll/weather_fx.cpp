// Weather sounds. The renderer runs the map's weather (rain, lightning, wind; rt/data/weather.json)
// and ref_gl publishes it in rt_weather_* cvars, with how the rain is heard where the player is
// (sound rays through the map: rt_weather_outdoor how much, rt_weather_muffle how much of it only
// off walls, rt_weather_roof a rained-on roof just overhead). This plays:
//  - rain outside, crisp, as loud as the open air is close and in sight
//  - the same rain muffled, heard through doors and down corridors, gone deep inside
//  - rain drumming on the roof right overhead
//  - storm wind, and thunder after each strike (later and softer the farther it was, muffled
//    indoors)

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "event_api.h"
#include "weather_fx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
const int WFX_SND_STOP = 1 << 5;
const int WFX_SND_CHANGE_VOL = 1 << 6;

struct Loop
{
	const char *sample;
	float volume; // what is playing
	bool playing;
};

Loop g_loops[] = {
	// a downpour
	{ "weather/rain_out.wav", 0.0f, false },
	{ "weather/rain_far.wav", 0.0f, false },
	{ "weather/rain_in.wav", 0.0f, false },
	// soft rain
	{ "weather/rain_soft_out.wav", 0.0f, false },
	{ "weather/rain_soft_far.wav", 0.0f, false },
	{ "weather/rain_soft_in.wav", 0.0f, false },
	// drizzle: only close by, nothing through walls or on roofs
	{ "weather/rain_drizzle_out.wav", 0.0f, false },
	{ "weather/wind_storm.wav", 0.0f, false },
};
enum { LOOP_RAIN_OUT, LOOP_RAIN_FAR, LOOP_RAIN_IN, LOOP_SOFT_OUT, LOOP_SOFT_FAR, LOOP_SOFT_IN, LOOP_DRIZZLE,
	LOOP_WIND, LOOP_COUNT };

float g_outdoor;      // smoothed rt_weather_outdoor
float g_muffle;       // smoothed rt_weather_muffle
float g_roof;         // smoothed rt_weather_roof
float g_nextUpdate;
int g_lastStrikes = -1;
float g_thunderAt = -1.0f;
float g_thunderVolume;
int g_thunderKind; // 0 close, 1 far, 2 muffled
float g_lastFrame;

cvar_t *cl_weather_volume;

float Cvar( const char *name )
{
	return gEngfuncs.pfnGetCvarFloat( name );
}

void SetLoop( Loop &loop, float volume )
{
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	if( !local )
		return;
	volume = volume < 0.0f ? 0.0f : ( volume > 1.0f ? 1.0f : volume );
	if( volume < 0.01f )
	{
		if( loop.playing )
			gEngfuncs.pEventAPI->EV_StopSound( local->index, CHAN_STATIC, loop.sample );
		loop.playing = false;
		loop.volume = 0.0f;
		return;
	}
	if( !loop.playing )
	{
		gEngfuncs.pEventAPI->EV_PlaySound( local->index, local->origin, CHAN_STATIC, loop.sample, volume, ATTN_NONE, 0, PITCH_NORM );
		loop.playing = true;
		loop.volume = volume;
	}
	else if( fabsf( volume - loop.volume ) > 0.02f )
	{
		gEngfuncs.pEventAPI->EV_PlaySound( local->index, local->origin, CHAN_STATIC, loop.sample, volume, ATTN_NONE, WFX_SND_CHANGE_VOL, PITCH_NORM );
		loop.volume = volume;
	}
}
}

void WeatherFx_Init( void )
{
	cl_weather_volume = CVAR_CREATE( "cl_weather_volume", "1", FCVAR_ARCHIVE );
}

void WeatherFx_Reset( void )
{
	// the engine drops the loops with the level
	for( int i = 0; i < LOOP_COUNT; ++i )
	{
		g_loops[i].playing = false;
		g_loops[i].volume = 0.0f;
	}
	g_lastStrikes = -1;
	g_thunderAt = -1.0f;
	g_nextUpdate = 0.0f;
	g_outdoor = 0.0f;
	g_muffle = 1.0f;
	g_roof = 0.0f;
	g_lastFrame = 0.0f;
}

void WeatherFx_Frame( void )
{
	const float now = gEngfuncs.GetClientTime();
	if( now < g_lastFrame - 1.0f )
		WeatherFx_Reset(); // a new level started the clock over
	const float dt = Q_max( 0.0f, Q_min( 0.25f, now - g_lastFrame ));
	g_lastFrame = now;

	const float master = cl_weather_volume ? Q_max( 0.0f, cl_weather_volume->value ) : 1.0f;
	const float rain = Cvar( "rt_weather_rain" );
	const float wind = Cvar( "rt_weather_wind" );
	// ease between inside and out so a doorway is a fade, not a cut
	const float k = Q_min( 1.0f, dt * 3.0f );
	g_outdoor += ( Cvar( "rt_weather_outdoor" ) - g_outdoor ) * k;
	g_muffle += ( Cvar( "rt_weather_muffle" ) - g_muffle ) * k;
	g_roof += ( Cvar( "rt_weather_roof" ) - g_roof ) * k;

	if( now >= g_nextUpdate )
	{
		g_nextUpdate = now + 0.1f;
		// each kind of rain has its own sound; how hard it rains changes it less than the kind
		const int kind = (int)( Cvar( "rt_weather_rain_kind" ) + 0.5f );
		const float r = rain > 0.0f ? ( 0.55f + 0.45f * rain ) * master : 0.0f;
		// heard: how much rain reaches the ear, on a loudness curve (a doorway is still loud)
		const float heard = powf( Q_max( 0.0f, Q_min( 1.0f, g_outdoor * 1.6f )), 0.75f );
		const float out = r * heard * ( 1.0f - 0.85f * g_muffle );
		const float far = r * heard * ( 0.2f + 0.8f * g_muffle );
		SetLoop( g_loops[LOOP_RAIN_OUT], kind == 0 ? out * 0.8f : 0.0f );
		SetLoop( g_loops[LOOP_RAIN_FAR], kind == 0 ? far * 0.7f : 0.0f );
		SetLoop( g_loops[LOOP_RAIN_IN], kind == 0 ? r * g_roof * 0.5f : 0.0f );
		SetLoop( g_loops[LOOP_SOFT_OUT], kind == 1 ? out * 0.65f : 0.0f );
		SetLoop( g_loops[LOOP_SOFT_FAR], kind == 1 ? far * 0.5f : 0.0f );
		SetLoop( g_loops[LOOP_SOFT_IN], kind == 1 ? r * g_roof * 0.45f : 0.0f );
		// drizzle is heard only in it
		SetLoop( g_loops[LOOP_DRIZZLE], kind == 2 ? r * powf( Q_max( 0.0f, g_outdoor ), 2.0f ) * ( 1.0f - g_muffle ) * 0.45f : 0.0f );
		SetLoop( g_loops[LOOP_WIND], wind * master * ( 0.08f + 0.92f * heard ) * 0.55f );
	}

	// thunder: light travels at once, the sound takes its time
	const int strikes = (int)Cvar( "rt_weather_strikes" );
	if( g_lastStrikes < 0 )
		g_lastStrikes = strikes;
	if( strikes != g_lastStrikes )
	{
		g_lastStrikes = strikes;
		const float distance = Q_max( 0.0f, Q_min( 1.0f, Cvar( "rt_weather_strike_dist" )));
		const float age = Q_max( 0.0f, Cvar( "rt_weather_strike_age" ));
		g_thunderAt = now + Q_max( 0.0f, 0.12f + distance * 6.5f - age );
		// thunder carries through walls, but dull
		const float heard = Q_min( 1.0f, g_outdoor * 2.0f );
		g_thunderKind = heard < 0.3f ? 2 : ( distance < 0.3f ? 0 : 1 );
		g_thunderVolume = ( 1.0f - 0.5f * distance ) * ( g_thunderKind == 2 ? 0.55f + 0.6f * heard : 0.6f + 0.4f * heard );
	}
	if( g_thunderAt >= 0.0f && now >= g_thunderAt )
	{
		g_thunderAt = -1.0f;
		cl_entity_t *local = gEngfuncs.GetLocalPlayer();
		if( local )
		{
			char sample[64];
			if( g_thunderKind == 0 )
				snprintf( sample, sizeof( sample ), "weather/thunder_close%d.wav", gEngfuncs.pfnRandomLong( 1, 3 ));
			else if( g_thunderKind == 1 )
				snprintf( sample, sizeof( sample ), "weather/thunder_far%d.wav", gEngfuncs.pfnRandomLong( 1, 3 ));
			else
				snprintf( sample, sizeof( sample ), "weather/thunder_muffled%d.wav", gEngfuncs.pfnRandomLong( 1, 2 ));
			gEngfuncs.pEventAPI->EV_PlaySound( local->index, local->origin, CHAN_AUTO, sample,
				Q_min( 1.0f, g_thunderVolume * master ), ATTN_NONE, 0, gEngfuncs.pfnRandomLong( 90, 105 ));
		}
	}
	(void)WFX_SND_STOP;
}
