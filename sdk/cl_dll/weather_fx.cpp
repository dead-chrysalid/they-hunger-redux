// Weather sounds. The renderer runs the map's weather (rain, lightning, wind; rt/data/weather.json)
// and ref_gl publishes it in rt_weather_* cvars, with how the rain is heard where the player is
// (sound rays through the map: rt_weather_outdoor how much, rt_weather_muffle how much of it only
// off walls, rt_weather_roof a rained-on roof just overhead).
//
// Sound design by rain kind:
//  - Downpour / thunderstorm (kind 0): full continuous rain loops (out, muffled far, roof) + wind + thunder.
//  - Soft rain (kind 1) & Drizzle (kind 2): very gentle, low-level air bed + spatialized 3D one-shot
//    droplets falling organically here and there around the player (plus soft roof taps overhead when
//    sheltered), all live-tweakable via archived cl_weather_* cvars.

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
const float WFX_TAU = 6.28318530718f;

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
	// soft rain (gentle low-level air bed behind 3D droplets)
	{ "weather/rain_soft_out.wav", 0.0f, false },
	{ "weather/rain_soft_far.wav", 0.0f, false },
	{ "weather/rain_soft_in.wav", 0.0f, false },
	// drizzle (barely-there air bed behind 3D droplets)
	{ "weather/rain_drizzle_out.wav", 0.0f, false },
	{ "weather/wind_storm.wav", 0.0f, false },
};
enum { LOOP_RAIN_OUT, LOOP_RAIN_FAR, LOOP_RAIN_IN, LOOP_SOFT_OUT, LOOP_SOFT_FAR, LOOP_SOFT_IN, LOOP_DRIZZLE,
	LOOP_WIND, LOOP_COUNT };

float g_outdoor;      // smoothed rt_weather_outdoor
float g_muffle;       // smoothed rt_weather_muffle
float g_roof;         // smoothed rt_weather_roof
float g_nextUpdate;
float g_nextDropAt;
float g_nextRoofDropAt;
int g_lastStrikes = -1;
float g_thunderAt = -1.0f;
float g_thunderVolume;
int g_thunderKind; // 0 close, 1 far, 2 muffled
float g_lastFrame;

cvar_t *cl_weather_volume;
cvar_t *cl_weather_rain_bed;
cvar_t *cl_weather_rain_drops_rate;
cvar_t *cl_weather_rain_drops_vol;
cvar_t *cl_weather_drizzle_bed;
cvar_t *cl_weather_drizzle_drops_rate;
cvar_t *cl_weather_drizzle_drops_vol;
cvar_t *cl_weather_roof_drops_rate;
cvar_t *cl_weather_drops_min_dist;
cvar_t *cl_weather_drops_max_dist;
cvar_t *cl_weather_drops_pitch_var;
cvar_t *cl_weather_drops_cluster;

float Cvar( const char *name )
{
	return gEngfuncs.pfnGetCvarFloat( name );
}

float CvarVal( cvar_t *cv, float fallback )
{
	return cv ? cv->value : fallback;
}

float ClampF( float v, float lo, float hi )
{
	return v < lo ? lo : ( v > hi ? hi : v );
}

// Poisson inter-arrival interval for organic, non-periodic droplet timing
float NextPoissonDelay( float ratePerSec )
{
	if( ratePerSec <= 0.01f )
		return 1.0f;
	const float u = ClampF( gEngfuncs.pfnRandomFloat( 0.02f, 1.0f ), 0.02f, 1.0f );
	return ClampF( -logf( u ) / ratePerSec, 0.03f, 3.5f );
}

void PlaySpatialDrop( const cl_entity_t *local, const char *sample, float vol, float minDist, float maxDist,
	float zMin, float zMax, float muffle, float pitchVar )
{
	vol = ClampF( vol, 0.0f, 1.0f );
	if( vol < 0.01f || !local )
		return;

	const float ang = gEngfuncs.pfnRandomFloat( 0.0f, WFX_TAU );
	const float lo = Q_max( 12.0f, minDist );
	const float hi = Q_max( lo + 10.0f, maxDist );
	// sqrt distribution spreads droplets evenly over area instead of clumping at the player
	const float dist = lo + ( hi - lo ) * sqrtf( gEngfuncs.pfnRandomFloat( 0.0f, 1.0f ));

	float pos[3];
	pos[0] = local->origin[0] + cosf( ang ) * dist;
	pos[1] = local->origin[1] + sinf( ang ) * dist;
	pos[2] = local->origin[2] + gEngfuncs.pfnRandomFloat( zMin, zMax );

	const float pv = ClampF( pitchVar, 0.0f, 40.0f );
	const float basePitch = 100.0f - muffle * 10.0f;
	const int pitch = (int)ClampF( basePitch + gEngfuncs.pfnRandomFloat( -pv, pv ), 60.0f, 145.0f );

	gEngfuncs.pEventAPI->EV_PlaySound( 0, pos, CHAN_AUTO, sample, vol, ATTN_STATIC, 0, pitch );
}

void SetLoop( Loop &loop, float volume )
{
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	if( !local )
		return;
	volume = ClampF( volume, 0.0f, 1.0f );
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

void WeatherAudioStatus_f( void )
{
	const int kind = (int)( Cvar( "rt_weather_rain_kind" ) + 0.5f );
	const char *kindName = kind == 0 ? "downpour" : ( kind == 1 ? "soft_rain" : "drizzle" );
	gEngfuncs.Con_Printf( "weather audio: kind=%s rain=%.2f outdoor=%.2f muffle=%.2f roof=%.2f\n",
		kindName, Cvar( "rt_weather_rain" ), g_outdoor, g_muffle, g_roof );
	gEngfuncs.Con_Printf( "  cl_weather_volume             = %.2f\n", CvarVal( cl_weather_volume, 1.0f ));
	gEngfuncs.Con_Printf( "  cl_weather_rain_bed           = %.2f  (soft rain continuous bed; 0 = droplets only)\n", CvarVal( cl_weather_rain_bed, 0.16f ));
	gEngfuncs.Con_Printf( "  cl_weather_rain_drops_rate    = %.2f  (soft rain droplets/sec)\n", CvarVal( cl_weather_rain_drops_rate, 6.5f ));
	gEngfuncs.Con_Printf( "  cl_weather_rain_drops_vol     = %.2f  (soft rain droplet volume)\n", CvarVal( cl_weather_rain_drops_vol, 0.26f ));
	gEngfuncs.Con_Printf( "  cl_weather_drizzle_bed        = %.2f  (drizzle continuous bed; 0 = droplets only)\n", CvarVal( cl_weather_drizzle_bed, 0.04f ));
	gEngfuncs.Con_Printf( "  cl_weather_drizzle_drops_rate = %.2f  (drizzle droplets/sec)\n", CvarVal( cl_weather_drizzle_drops_rate, 2.2f ));
	gEngfuncs.Con_Printf( "  cl_weather_drizzle_drops_vol  = %.2f  (drizzle droplet volume)\n", CvarVal( cl_weather_drizzle_drops_vol, 0.18f ));
	gEngfuncs.Con_Printf( "  cl_weather_roof_drops_rate    = %.2f  (soft rain overhead roof taps/sec)\n", CvarVal( cl_weather_roof_drops_rate, 3.5f ));
	gEngfuncs.Con_Printf( "  cl_weather_drops_min_dist     = %.0f  (min 3D droplet distance)\n", CvarVal( cl_weather_drops_min_dist, 45.0f ));
	gEngfuncs.Con_Printf( "  cl_weather_drops_max_dist     = %.0f  (max 3D droplet distance)\n", CvarVal( cl_weather_drops_max_dist, 210.0f ));
	gEngfuncs.Con_Printf( "  cl_weather_drops_pitch_var    = %.0f  (random pitch spread +-%%)\n", CvarVal( cl_weather_drops_pitch_var, 18.0f ));
	gEngfuncs.Con_Printf( "  cl_weather_drops_cluster      = %.2f  (chance of soft double-drop)\n", CvarVal( cl_weather_drops_cluster, 0.20f ));
}
}

void WeatherFx_Init( void )
{
	cl_weather_volume             = CVAR_CREATE( "cl_weather_volume", "1", FCVAR_ARCHIVE );
	cl_weather_rain_bed           = CVAR_CREATE( "cl_weather_rain_bed", "0.16", FCVAR_ARCHIVE );
	cl_weather_rain_drops_rate    = CVAR_CREATE( "cl_weather_rain_drops_rate", "6.5", FCVAR_ARCHIVE );
	cl_weather_rain_drops_vol     = CVAR_CREATE( "cl_weather_rain_drops_vol", "0.26", FCVAR_ARCHIVE );
	cl_weather_drizzle_bed        = CVAR_CREATE( "cl_weather_drizzle_bed", "0.04", FCVAR_ARCHIVE );
	cl_weather_drizzle_drops_rate = CVAR_CREATE( "cl_weather_drizzle_drops_rate", "2.2", FCVAR_ARCHIVE );
	cl_weather_drizzle_drops_vol  = CVAR_CREATE( "cl_weather_drizzle_drops_vol", "0.18", FCVAR_ARCHIVE );
	cl_weather_roof_drops_rate    = CVAR_CREATE( "cl_weather_roof_drops_rate", "3.5", FCVAR_ARCHIVE );
	cl_weather_drops_min_dist     = CVAR_CREATE( "cl_weather_drops_min_dist", "45", FCVAR_ARCHIVE );
	cl_weather_drops_max_dist     = CVAR_CREATE( "cl_weather_drops_max_dist", "210", FCVAR_ARCHIVE );
	cl_weather_drops_pitch_var    = CVAR_CREATE( "cl_weather_drops_pitch_var", "18", FCVAR_ARCHIVE );
	cl_weather_drops_cluster      = CVAR_CREATE( "cl_weather_drops_cluster", "0.20", FCVAR_ARCHIVE );
	gEngfuncs.pfnAddCommand( "weather_audio_status", WeatherAudioStatus_f );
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
	g_nextDropAt = 0.0f;
	g_nextRoofDropAt = 0.0f;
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

	const float master = Q_max( 0.0f, CvarVal( cl_weather_volume, 1.0f ));
	const float rain = Cvar( "rt_weather_rain" );
	const float wind = Cvar( "rt_weather_wind" );
	const int kind = (int)( Cvar( "rt_weather_rain_kind" ) + 0.5f );

	// ease between inside and out so a doorway is a fade, not a cut
	const float k = Q_min( 1.0f, dt * 3.0f );
	g_outdoor += ( Cvar( "rt_weather_outdoor" ) - g_outdoor ) * k;
	g_muffle += ( Cvar( "rt_weather_muffle" ) - g_muffle ) * k;
	g_roof += ( Cvar( "rt_weather_roof" ) - g_roof ) * k;

	const float heard = powf( ClampF( g_outdoor * 1.6f, 0.0f, 1.0f ), 0.75f );

	if( now >= g_nextUpdate )
	{
		g_nextUpdate = now + 0.1f;
		const float r = rain > 0.0f ? ( 0.55f + 0.45f * rain ) * master : 0.0f;
		const float out = r * heard * ( 1.0f - 0.85f * g_muffle );
		const float far = r * heard * ( 0.2f + 0.8f * g_muffle );

		// Downpour / thunderstorm: full continuous rain loops
		SetLoop( g_loops[LOOP_RAIN_OUT], kind == 0 ? out * 0.8f : 0.0f );
		SetLoop( g_loops[LOOP_RAIN_FAR], kind == 0 ? far * 0.7f : 0.0f );
		SetLoop( g_loops[LOOP_RAIN_IN], kind == 0 ? r * g_roof * 0.5f : 0.0f );

		// Soft rain & drizzle: very quiet distant air bed (tweakable down to 0)
		const float softBed = Q_max( 0.0f, CvarVal( cl_weather_rain_bed, 0.16f ));
		const float drizzleBed = Q_max( 0.0f, CvarVal( cl_weather_drizzle_bed, 0.04f ));
		SetLoop( g_loops[LOOP_SOFT_OUT], kind == 1 ? out * softBed * 0.65f : 0.0f );
		SetLoop( g_loops[LOOP_SOFT_FAR], kind == 1 ? far * softBed * 0.50f : 0.0f );
		SetLoop( g_loops[LOOP_SOFT_IN], kind == 1 ? r * g_roof * softBed * 0.35f : 0.0f );
		SetLoop( g_loops[LOOP_DRIZZLE], kind == 2 ? r * powf( Q_max( 0.0f, g_outdoor ), 1.6f ) * ( 1.0f - g_muffle ) * drizzleBed * 0.6f : 0.0f );

		SetLoop( g_loops[LOOP_WIND], wind * master * ( 0.08f + 0.92f * heard ) * 0.55f );
	}

	// Spatialized 3D soft droplets falling here and there for normal rain (kind 1) and drizzle (kind 2)
	if( rain > 0.01f && master > 0.01f && ( kind == 1 || kind == 2 ))
	{
		cl_entity_t *local = gEngfuncs.GetLocalPlayer();
		if( local )
		{
			const float minDist = CvarVal( cl_weather_drops_min_dist, 45.0f );
			const float maxDist = CvarVal( cl_weather_drops_max_dist, 210.0f );
			const float pitchVar = CvarVal( cl_weather_drops_pitch_var, 18.0f );
			const float cluster = ClampF( CvarVal( cl_weather_drops_cluster, 0.20f ), 0.0f, 0.8f );
			const float rainScale = 0.45f + 0.55f * ClampF( rain, 0.0f, 1.0f );

			// Outdoor / doorway droplets
			const float exposure = kind == 2
				? powf( Q_max( 0.0f, g_outdoor ), 1.3f ) * ( 1.0f - 0.85f * g_muffle )
				: heard * ( 1.0f - 0.55f * g_muffle );
			const float baseRate = kind == 1
				? Q_max( 0.0f, CvarVal( cl_weather_rain_drops_rate, 6.5f ))
				: Q_max( 0.0f, CvarVal( cl_weather_drizzle_drops_rate, 2.2f ));
			const float baseVol = kind == 1
				? Q_max( 0.0f, CvarVal( cl_weather_rain_drops_vol, 0.26f ))
				: Q_max( 0.0f, CvarVal( cl_weather_drizzle_drops_vol, 0.18f ));
			const float effRate = baseRate * rainScale * ClampF( exposure * 1.25f, 0.0f, 1.0f );

			if( effRate > 0.05f && baseVol > 0.005f && exposure > 0.05f )
			{
				if( g_nextDropAt <= 0.0f || g_nextDropAt > now + 4.0f )
					g_nextDropAt = now + NextPoissonDelay( effRate );

				int spawned = 0;
				while( now >= g_nextDropAt && spawned < 2 )
				{
					char sample[48];
					if( kind == 1 )
						snprintf( sample, sizeof( sample ), "weather/drop_soft%d.wav", gEngfuncs.pfnRandomLong( 1, 6 ));
					else
						snprintf( sample, sizeof( sample ), "weather/drop_drizzle%d.wav", gEngfuncs.pfnRandomLong( 1, 6 ));

					const float jitter = gEngfuncs.pfnRandomFloat( 0.50f, 1.0f );
					const float vol = baseVol * master * rainScale * exposure * jitter;
					PlaySpatialDrop( local, sample, vol, minDist, maxDist, -24.0f, 56.0f, g_muffle, pitchVar );

					const bool doCluster = gEngfuncs.pfnRandomFloat( 0.0f, 1.0f ) < cluster;
					const float delay = doCluster
						? gEngfuncs.pfnRandomFloat( 0.045f, 0.14f )
						: NextPoissonDelay( effRate );
					g_nextDropAt = ( spawned == 0 ? now : g_nextDropAt ) + delay;
					spawned++;
				}
			}
			else
			{
				g_nextDropAt = now + 0.15f;
			}

			// Cozy overhead roof taps when sheltered under a roof in soft rain
			if( kind == 1 && g_roof > 0.12f )
			{
				const float roofRate = Q_max( 0.0f, CvarVal( cl_weather_roof_drops_rate, 3.5f )) * rainScale * g_roof;
				if( roofRate > 0.05f && baseVol > 0.005f )
				{
					if( g_nextRoofDropAt <= 0.0f || g_nextRoofDropAt > now + 4.0f )
						g_nextRoofDropAt = now + NextPoissonDelay( roofRate );

					if( now >= g_nextRoofDropAt )
					{
						char sample[48];
						snprintf( sample, sizeof( sample ), "weather/drop_roof%d.wav", gEngfuncs.pfnRandomLong( 1, 4 ));
						const float vol = baseVol * master * rainScale * g_roof * gEngfuncs.pfnRandomFloat( 0.55f, 1.0f ) * 0.9f;
						PlaySpatialDrop( local, sample, vol, 20.0f, 140.0f, 72.0f, 136.0f, 0.25f, pitchVar * 0.7f );
						g_nextRoofDropAt = now + NextPoissonDelay( roofRate );
					}
				}
			}
			else
			{
				g_nextRoofDropAt = now + 0.2f;
			}
		}
	}

	// thunder: light travels at once, the sound takes its time
	const int strikes = (int)Cvar( "rt_weather_strikes" );
	if( g_lastStrikes < 0 )
		g_lastStrikes = strikes;
	if( strikes != g_lastStrikes )
	{
		g_lastStrikes = strikes;
		const float distance = ClampF( Cvar( "rt_weather_strike_dist" ), 0.0f, 1.0f );
		const float age = Q_max( 0.0f, Cvar( "rt_weather_strike_age" ));
		g_thunderAt = now + Q_max( 0.0f, 0.12f + distance * 6.5f - age );
		// thunder carries through walls, but dull
		const float thHeard = Q_min( 1.0f, g_outdoor * 2.0f );
		g_thunderKind = thHeard < 0.3f ? 2 : ( distance < 0.3f ? 0 : 1 );
		g_thunderVolume = ( 1.0f - 0.5f * distance ) * ( g_thunderKind == 2 ? 0.55f + 0.6f * thHeard : 0.6f + 0.4f * thHeard );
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
