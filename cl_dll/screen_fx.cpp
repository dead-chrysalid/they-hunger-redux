// They Hunger Redux: screen effects state. See screen_fx.h.
//
// _rt_fx = "inventory pulseAge pulseStrength breathless exhaustion danger healAge
//           age code strength (x4 hits)"
// The tuning (presets, strengths, colours) lives in the renderer's rt_vhs_* and
// rt_fx_* cvars, under Game tuning > Screen effects.

#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>

#include "hud.h"
#include "cl_util.h"
#include "screen_fx.h"

#define FX_HITS 4

enum
{
	FX_KIND_GENERAL = 0,
	FX_KIND_CLAW = 1,
	FX_KIND_BULLET = 2,
};

struct FxHit
{
	float start;    // on the game clock
	int code;
	float strength;
};

static FxHit g_Hits[FX_HITS];
static int g_iNextHit;
static int g_iHitId;
static float g_flGameClock;     // advances only while the game runs (blood freezes in a pause)
static float g_flLastHudTime = -1.0f;
static float g_flLastReal = -1.0f;
static float g_flLastGameClock;
static float g_flPulseStart = -100.0f, g_flPulseStrength;
static float g_flHealStart = -100.0f;
static float g_flInventory, g_flDanger, g_flBreath, g_flExhaust, g_flRage;
static char g_szLast[320];
static float g_flHeartLevel, g_flHeartPhase, g_flBeatStart = -100.0f;
static cvar_t *hud_fx_heart_start, *hud_fx_heart_volume, *hud_inv_dim_cvar;
static float g_flTestBreath = -1.0f, g_flTestExhaust = -1.0f; // fx_body overrides for checks

static float RealTime( void )
{
	return (float)gEngfuncs.pfnSys_FloatTime();
}

static float Clamp01( float v )
{
	return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v );
}

static float Approach( float v, float target, float upPerSec, float downPerSec, float dt )
{
	if( v < target ) return Q_min( target, v + dt * upPerSec );
	return Q_max( target, v - dt * downPerSec );
}

void ScreenFx_Reset( void )
{
	memset( g_Hits, 0, sizeof( g_Hits ));
	for( int i = 0; i < FX_HITS; ++i )
		g_Hits[i].start = -100.0f;
	g_iNextHit = 0;
	g_flPulseStart = g_flHealStart = -100.0f;
	g_flInventory = g_flDanger = g_flBreath = g_flExhaust = g_flRage = 0.0f;
	g_flHeartLevel = g_flHeartPhase = 0.0f;
	g_flBeatStart = -100.0f;
}

// direction of the hit around the view: 0 front, quarter turn right, half behind (0..63)
static int HitDirection( const float *vecFrom )
{
	if( !vecFrom || ( vecFrom[0] == 0.0f && vecFrom[1] == 0.0f && vecFrom[2] == 0.0f ))
		return 0;
	cl_entity_t *player = gEngfuncs.GetLocalPlayer();
	if( !player )
		return 0;
	float angles[3], forward[3], right[3], up[3];
	gEngfuncs.GetViewAngles( angles );
	angles[0] = 0.0f; // only the heading matters
	AngleVectors( angles, forward, right, up );
	const float dx = vecFrom[0] - player->origin[0], dy = vecFrom[1] - player->origin[1];
	const float f = dx * forward[0] + dy * forward[1];
	const float r = dx * right[0] + dy * right[1];
	if( fabsf( f ) + fabsf( r ) < 1.0f )
		return 0;
	float a = atan2f( r, f ); // 0 front, +right
	if( a < 0.0f ) a += 6.2831853f;
	return (int)( a / 6.2831853f * 64.0f + 0.5f ) & 63;
}

static void AddHit( int kind, int dir, float strength )
{
	FxHit &hit = g_Hits[g_iNextHit];
	g_iNextHit = ( g_iNextHit + 1 ) % FX_HITS;
	g_iHitId = ( g_iHitId + 1 ) & 255;
	hit.start = g_flGameClock;
	hit.code = kind + 4 * dir + 256 * g_iHitId;
	hit.strength = strength;
}

void ScreenFx_Splash( float strength )
{
	if( strength > 0.0f )
		AddHit( FX_KIND_GENERAL, 0, Q_min( 1.0f, strength ));
}

void ScreenFx_SetRage( float level )
{
	g_flRage = Clamp01( level );
}

void ScreenFx_Damage( int damage, long bitsDamage, const float *vecFrom )
{
	if( damage <= 0 )
		return;

	// the tape flinches on every hit
	const float pulse = Q_min( 0.7f, 0.2f + damage / 60.0f );
	const float now = RealTime();
	const float left = ( now - g_flPulseStart < 0.5f ) ? g_flPulseStrength * ( 1.0f - ( now - g_flPulseStart ) / 0.5f ) : 0.0f;
	g_flPulseStart = now;
	g_flPulseStrength = Q_max( pulse, left );

	// no blood from drowning, poison, gas, radiation, shocks and burns
	const long bloodless = DMG_DROWN | DMG_POISON | DMG_NERVEGAS | DMG_RADIATION | DMG_SHOCK | DMG_BURN | DMG_FREEZE | DMG_ACID | DMG_SLOWBURN | DMG_SLOWFREEZE;
	const long bloody = DMG_BULLET | DMG_SLASH | DMG_CLUB | DMG_BLAST | DMG_FALL | DMG_CRUSH;
	if(( bitsDamage & bloodless ) && !( bitsDamage & bloody ))
		return;

	int kind = FX_KIND_GENERAL;
	if( bitsDamage & DMG_BULLET ) kind = FX_KIND_BULLET;
	else if( bitsDamage & DMG_SLASH ) kind = FX_KIND_CLAW;

	AddHit( kind, HitDirection( vecFrom ), Q_min( 1.0f, 0.35f + damage / 45.0f ));
}

void ScreenFx_Heal( void )
{
	g_flHealStart = RealTime();
}

void ScreenFx_Frame( void )
{
	const float real = RealTime();
	const float dtReal = g_flLastReal < 0.0f ? 0.0f : Q_min( 0.1f, Q_max( 0.0f, real - g_flLastReal ));
	g_flLastReal = real;

	// the game clock follows client time; a new map restarts it
	const float hudTime = gHUD.m_flTime;
	if( g_flLastHudTime < 0.0f || hudTime < g_flLastHudTime - 1.0f )
	{
		if( g_flLastHudTime >= 0.0f )
			ScreenFx_Reset();
		g_flLastHudTime = hudTime;
	}
	g_flGameClock += Q_min( 0.1f, Q_max( 0.0f, hudTime - g_flLastHudTime ));
	g_flLastHudTime = hudTime;

	const bool alive = !gHUD.m_fPlayerDead && gHUD.m_Inventory.Health() > 0;

	// inventory channel
	g_flInventory = Approach( g_flInventory, gHUD.m_Inventory.IsOpen() ? 1.0f : 0.0f, 1.0f / 0.22f, 1.0f / 0.15f, dtReal );

	// Danger: the heartbeat vignette
	const bool danger = alive && gHUD.m_Inventory.HealthState() == INV_HEALTH_DANGER;
	g_flDanger = Approach( g_flDanger, Q_max( danger ? 1.0f : 0.0f, alive ? g_flRage * 1.5f : 0.0f ), 1.0f / 0.6f, 1.0f / 1.2f, dtReal );

	// air: the picture closes in over the last third of the O2
	float breath = 0.0f, tired = 0.0f;
	if( alive )
	{
		const float f = gHUD.m_Stamina.Fraction();
		if( gHUD.m_Stamina.Mode() == 1 )
			breath = Clamp01(( 0.3f - f ) / 0.3f );
		else if( gHUD.m_Stamina.Mode() == 0 )
		{
			const float start = hud_fx_heart_start ? Q_max( 0.05f, hud_fx_heart_start->value ) : 0.3f;
			tired = powf( Clamp01(( start - f ) / start ), 1.3f );
		}
	}
	if( g_flTestBreath >= 0.0f ) breath = g_flTestBreath;
	if( g_flTestExhaust >= 0.0f ) tired = g_flTestExhaust;
	g_flBreath = Approach( g_flBreath, breath, 1.0f / 0.4f, 1.0f / 1.0f, dtReal );

	// stamina: a heartbeat that gets faster and harder as it runs out, and calms
	// down slowly as it comes back. The game clock drives it, so it waits in a pause.
	const float dtGame = g_flGameClock - g_flLastGameClock;
	g_flLastGameClock = g_flGameClock;
	g_flHeartLevel = Approach( g_flHeartLevel, tired, 1.0f / 0.5f, 1.0f / 3.0f, dtGame );
	g_flExhaust = g_flHeartLevel;
	float beat = 0.0f;
	if( g_flHeartLevel > 0.02f || g_flGameClock - g_flBeatStart < 1.0f )
	{
		// resting ~57 bpm, racing ~90 bpm at empty: a heart, not a drum roll
		const float rate = 0.95f + 0.55f * powf( g_flHeartLevel, 1.2f ); // beats per second
		g_flHeartPhase += dtGame * rate;
		if( g_flHeartPhase >= 1.0f )
		{
			g_flHeartPhase -= floorf( g_flHeartPhase );
			if( g_flHeartLevel > 0.04f )
			{
				g_flBeatStart = g_flGameClock;
				const float vol = ( 0.15f + 0.85f * g_flHeartLevel ) * ( hud_fx_heart_volume ? hud_fx_heart_volume->value : 1.0f );
				if( vol > 0.01f )
					gEngfuncs.pfnPlaySoundByName( "player/heartbeat.wav", Q_min( 1.0f, vol ));
			}
		}
		// lub-dub, then a long rest (matches heartbeat.wav)
		const float t = g_flGameClock - g_flBeatStart;
		const float lub = ( t - 0.04f ) / 0.055f, dub = ( t - 0.21f ) / 0.05f;
		beat = Clamp01( expf( -lub * lub ) + 0.55f * expf( -dub * dub ));
	}
	else
		g_flHeartPhase = 0.0f;

	const float invDim = Clamp01( hud_inv_dim_cvar ? hud_inv_dim_cvar->value : 0.55f ) * g_flInventory;

	char buf[320];
	int n = snprintf( buf, sizeof( buf ), "%.3f %.3f %.3f %.3f %.3f %.3f %.3f",
		g_flInventory, real - g_flPulseStart, g_flPulseStrength, g_flBreath, g_flExhaust, g_flDanger,
		Q_min( real - g_flHealStart, 99.0f ));
	for( int i = 0; i < FX_HITS && n > 0 && n < (int)sizeof( buf ); ++i )
	{
		const FxHit &hit = g_Hits[i];
		const float age = g_flGameClock - hit.start;
		const bool live = hit.strength > 0.0f && age >= 0.0f && age < 10.0f;
		n += snprintf( buf + n, sizeof( buf ) - n, " %.3f %d %.3f", live ? age : -1.0f, live ? hit.code : 0, live ? hit.strength : 0.0f );
	}
	if( n > 0 && n < (int)sizeof( buf ))
		snprintf( buf + n, sizeof( buf ) - n, " %.3f %.3f", invDim, beat );
	if( strcmp( buf, g_szLast ))
	{
		strcpy( g_szLast, buf );
		gEngfuncs.Cvar_Set( "_rt_fx", buf );
	}
}

// ---- checks without enemies:
//   fx_hit general|claw|bullet [angle in degrees, 0 front, 90 right] [damage]
//   fx_heal
//   fx_body breath|exhaust <0..1>   (fx_body off clears)
static void FxHitCmd( void )
{
	const char *kind = gEngfuncs.Cmd_Argc() > 1 ? gEngfuncs.Cmd_Argv( 1 ) : "general";
	const float angle = gEngfuncs.Cmd_Argc() > 2 ? (float)atof( gEngfuncs.Cmd_Argv( 2 )) : 0.0f;
	const int damage = gEngfuncs.Cmd_Argc() > 3 ? atoi( gEngfuncs.Cmd_Argv( 3 )) : 25;
	const long bits = !strcmp( kind, "bullet" ) ? DMG_BULLET : !strcmp( kind, "claw" ) ? DMG_SLASH : DMG_CLUB;
	float from[3] = { 0, 0, 0 };
	cl_entity_t *player = gEngfuncs.GetLocalPlayer();
	if( player )
	{
		float angles[3], forward[3], right[3], up[3];
		gEngfuncs.GetViewAngles( angles );
		angles[0] = 0.0f;
		AngleVectors( angles, forward, right, up );
		const float a = angle * 3.14159265f / 180.0f;
		for( int i = 0; i < 3; ++i )
			from[i] = player->origin[i] + ( forward[i] * cosf( a ) + right[i] * sinf( a )) * 100.0f;
	}
	ScreenFx_Damage( damage, bits, from );
}

static void FxHealCmd( void )
{
	ScreenFx_Heal();
}

static void FxBodyCmd( void )
{
	const char *what = gEngfuncs.Cmd_Argc() > 1 ? gEngfuncs.Cmd_Argv( 1 ) : "off";
	const float v = gEngfuncs.Cmd_Argc() > 2 ? (float)atof( gEngfuncs.Cmd_Argv( 2 )) : 1.0f;
	if( !strcmp( what, "breath" )) g_flTestBreath = v;
	else if( !strcmp( what, "exhaust" )) g_flTestExhaust = v;
	else g_flTestBreath = g_flTestExhaust = -1.0f;
}

void ScreenFx_Init( void )
{
	hud_fx_heart_start = gEngfuncs.pfnRegisterVariable( "hud_fx_heart_start", "0.3", FCVAR_ARCHIVE ); // stamina share where the heartbeat starts
	hud_fx_heart_volume = gEngfuncs.pfnRegisterVariable( "hud_fx_heart_volume", "1", FCVAR_ARCHIVE );
	hud_inv_dim_cvar = gEngfuncs.pfnGetCvarPointer( "hud_inv_dim" );
	gEngfuncs.pfnAddCommand( "fx_hit", FxHitCmd );
	gEngfuncs.pfnAddCommand( "fx_heal", FxHealCmd );
	gEngfuncs.pfnAddCommand( "fx_body", FxBodyCmd );
}
