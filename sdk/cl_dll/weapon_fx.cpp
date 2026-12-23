// They Hunger Redux weapon effects, see weapon_fx.h.

#include <chrono>
#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "triangleapi.h"
#include "r_efx.h"
#include "event_api.h"
#include "pm_defs.h"
#include "turret_hud.h"
#include "weapon_fx.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

extern vec3_t v_origin, v_angles;
extern "C" int CL_IsThirdPerson( void );

#define FX_PI 3.14159265358979f
static inline void FxCross( const float *a, const float *b, float *out )
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}


namespace
{
enum FxKind
{
	FX_FLASH_STAR,   // camera-facing burst at the muzzle
	FX_FLASH_SIDE,   // flame tongue along the barrel
	FX_SMOKE,        // muzzle puff (lit, alpha blended)
	FX_WISP,         // lingering barrel smoke
	FX_TRACER,
	FX_BLOOD_DROP,   // flying droplet (lit, alpha blended), a streak when fast
	FX_BLOOD_MIST,   // fine spray around the hit
	FX_BLOOD_SPLAT,  // a droplet that landed, flat on the surface
	FX_TRAIL,        // bullet smoke trail puff, born as the round passes
	FX_WATER_DROP,   // thrown up by a splash, falls back into the water
	FX_WATER_RING,   // flat on the surface, spreading (ring or foam)
	FX_WATER_SPRAY   // white mist over a splash
};

struct FxParticle
{
	bool active;
	FxKind kind;
	int texture;
	float born, life;
	vec3_t org, vel, dir;
	float size0, size1;     // half extents (tracer: width)
	float length;           // flame / tracer length
	float rot, rotVel;
	float alpha;
	float drag, rise;
	int viewAttachment;     // >= 0: follows the rendered first-person muzzle
	vec3_t end;             // tracer target
	float speed;
	float color[3];         // blood
	float gravity;
};

struct PendingTracer
{
	bool active;
	float time;
	vec3_t start, end;
	float trail; // smoke trail strength to spawn with the tracer (0: none)
};

const int MAX_FX = 2048;
const int MAX_PENDING = 16;
FxParticle g_Fx[MAX_FX];
PendingTracer g_Pending[MAX_PENDING];

enum FxTexture { TEX_STAR0, TEX_STAR1, TEX_SIDE0, TEX_SIDE1, TEX_SMOKE0, TEX_SMOKE1, TEX_TRACER, TEX_GLOW,
	TEX_BLOOD_DROP, TEX_BLOOD_STREAK, TEX_TRAIL0, TEX_TRAIL1, TEX_TRAIL2, TEX_WATER_RING, TEX_WATER_FOAM, TEX_COUNT };
const char *const g_TexturePaths[TEX_COUNT] =
{
	"sprites/fx/flash_star0.png", "sprites/fx/flash_star1.png",
	"sprites/fx/flash_side0.png", "sprites/fx/flash_side1.png",
	"sprites/fx/smoke0.png", "sprites/fx/smoke1.png",
	"sprites/fx/tracer.png", "sprites/fx/glow.png",
	"sprites/fx/blood_drop.png", "sprites/fx/blood_streak.png",
	"sprites/fx/trail_smoke0.png", "sprites/fx/trail_smoke1.png", "sprites/fx/trail_smoke2.png",
	"sprites/fx/water_ring.png", "sprites/fx/water_foam.png"
};
HSPRITE g_Textures[TEX_COUNT];

cvar_t *cl_fx_enable;
cvar_t *cl_fx_trace;
cvar_t *cl_fx_flash_scale;
cvar_t *cl_fx_flash_life;
cvar_t *cl_fx_flash_brightness;
cvar_t *cl_fx_smoke_amount;
cvar_t *cl_fx_smoke_alpha;
cvar_t *cl_fx_wisp_amount;
cvar_t *cl_fx_wisp_alpha;       // barrel smoke opacity at full heat
cvar_t *cl_fx_smoke_glow;       // faint self-lit layer so smoke reads pale in dark rooms
cvar_t *cl_fx_tracer_speed;
cvar_t *cl_fx_tracer_length;
cvar_t *cl_fx_trail_follow;
cvar_t *cl_fx_trail_lag;
cvar_t *cl_fx_trail_delay;
cvar_t *cl_fx_trail_start;
cvar_t *cl_fx_tracer_width;
cvar_t *cl_fx_tracer_brightness;
cvar_t *cl_fx_tracer_skip;
cvar_t *cl_fx_blood;            // droplet amount
cvar_t *cl_fx_blood_size;
cvar_t *cl_fx_blood_speed;
cvar_t *cl_fx_blood_mist;       // mist opacity
cvar_t *cl_fx_blood_splat_life; // seconds a landed droplet stays
cvar_t *cl_fx_blood_glow;       // faint self-lit red so blood reads in the dark
cvar_t *cl_fx_trail;            // bullet smoke trail amount (0 = off)
cvar_t *cl_fx_trail_alpha;      // trail opacity at the impact end
cvar_t *cl_fx_trail_life;       // trail life multiplier

float g_flBarrelHeat;        // 0..1, builds up with shots and drives the wisps
float g_flLastShotTime = -1.0f;
float g_flNextWispTime;
float g_flLastViewMuzzleTime = -1.0f;
vec3_t g_vecLastViewMuzzle;  // rendered (scaled) first-person muzzle of the last flash
float g_flLastFrameTime = -1.0f;

float FxTime( void ) { return (float)gEngfuncs.GetClientTime(); }
float FxRandom( float lo, float hi ) { return gEngfuncs.pfnRandomFloat( lo, hi ); }

float ViewmodelScale( void )
{
	const float s = CVAR_GET_FLOAT( "r_viewmodel_scale" );
	return s > 0.01f && s <= 1.0f ? s : 1.0f;
}

// rendered first-person point -> where it is in the world (undo the eye scale)
void TrueFromRendered( const float *rendered, float *out )
{
	const float s = ViewmodelScale();
	for( int i = 0; i < 3; ++i )
		out[i] = v_origin[i] + ( rendered[i] - v_origin[i] ) / s;
}

FxParticle *Alloc( FxKind kind )
{
	FxParticle *oldest = &g_Fx[0];
	for( int i = 0; i < MAX_FX; ++i )
	{
		if( !g_Fx[i].active )
		{
			memset( &g_Fx[i], 0, sizeof( g_Fx[i] ));
			g_Fx[i].active = true;
			g_Fx[i].kind = kind;
			g_Fx[i].viewAttachment = -1;
			return &g_Fx[i];
		}
		if( g_Fx[i].born < oldest->born )
			oldest = &g_Fx[i];
	}
	memset( oldest, 0, sizeof( *oldest ));
	oldest->active = true;
	oldest->kind = kind;
	oldest->viewAttachment = -1;
	return oldest;
}

void SpawnTracer( const float *start, const float *end )
{
	if( !cl_fx_enable->value )
	{
		gEngfuncs.pEfxAPI->R_TracerEffect( (float *)start, (float *)end );
		return;
	}
	vec3_t dir;
	VectorSubtract( end, start, dir );
	const float distance = Length( dir );
	if( distance < 8.0f )
		return;
	VectorScale( dir, 1.0f / distance, dir );
	FxParticle *p = Alloc( FX_TRACER );
	p->texture = TEX_TRACER;
	p->born = FxTime();
	p->speed = Q_max( 500.0f, cl_fx_tracer_speed->value );
	p->life = distance / p->speed + 0.02f;
	VectorCopy( start, p->org );
	VectorCopy( end, p->end );
	VectorCopy( dir, p->dir );
	p->length = Q_max( 8.0f, cl_fx_tracer_length->value );
	p->size0 = Q_max( 0.05f, cl_fx_tracer_width->value ) * FxRandom( 0.85f, 1.15f );
	p->rot = FxRandom( 0.0f, 360.0f );
	p->alpha = 1.0f;
}

// A bullet's smoke trail: puffs along the path, born as the round passes, invisible near the
// shooter and thickest at the impact. 'strength' 1 = heavy rounds (buckshot, .357, rifle).
void SpawnTrail( const float *start, const float *end, float strength )
{
	const float amount = cl_fx_trail->value;
	if( amount <= 0.0f || strength <= 0.0f )
		return;
	vec3_t dir;
	VectorSubtract( end, start, dir );
	float distance = Length( dir );
	const float fadeStart = Q_max( 0.0f, cl_fx_trail_start->value );
	if( distance < fadeStart + 16.0f )
		return;
	VectorScale( dir, 1.0f / distance, dir );
	// a miss: a shorter trail that fades back out instead of ending at a hit
	const bool hit = distance < 4000.0f;
	distance = Q_min( distance, 1600.0f );

	const float spacing = Q_max( 8.0f, distance / ( 64.0f * Q_min( 2.0f, amount )));
	int spawned = 0;
	const float speed = Q_max( 500.0f, cl_fx_tracer_speed->value );
	const float now = FxTime();
	const float life = ( 0.7f + 0.9f * strength ) * Q_max( 0.1f, cl_fx_trail_life->value );
	for( float s = fadeStart; s < distance; s += spacing * FxRandom( 0.8f, 1.2f ))
	{
		const float x = ( s - fadeStart ) / Q_max( 1.0f, distance - fadeStart ); // 0..1 along
		float ramp = x * x * ( 3.0f - 2.0f * x );
		if( !hit )
			ramp *= 1.0f - x;
		if( ramp < 0.02f )
			continue;
		FxParticle *p = Alloc( FX_TRAIL );
		p->texture = TEX_TRAIL0 + gEngfuncs.pfnRandomLong( 0, 2 );
		// each puff appears once the round is `lag` units past it (default: the tracer's tail);
		// follow scales the speed the smoke catches up at (0: the whole trail at once)
		const float follow = cl_fx_trail_follow->value;
		const float lag = cl_fx_trail_lag->value >= 0.0f ? cl_fx_trail_lag->value : Q_max( 8.0f, cl_fx_tracer_length->value );
		p->born = now + Q_max( 0.0f, cl_fx_trail_delay->value ) + ( follow > 0.0f ? ( s + lag ) / ( speed * follow ) : 0.0f );
		p->life = life * FxRandom( 0.8f, 1.2f ) * ( 0.6f + 0.4f * ramp );
		for( int a = 0; a < 3; ++a )
		{
			p->org[a] = start[a] + dir[a] * s + FxRandom( -0.6f, 0.6f );
			p->vel[a] = dir[a] * FxRandom( 6.0f, 16.0f ) + FxRandom( -3.0f, 3.0f );
		}
		p->size0 = ( 2.5f + 2.0f * strength ) * FxRandom( 0.8f, 1.2f );
		p->size1 = p->size0 * ( 2.2f + 1.3f * strength ) * ( 0.7f + 0.3f * ramp );
		p->rot = FxRandom( 0.0f, 360.0f );
		p->rotVel = FxRandom( -25.0f, 25.0f );
		p->alpha = Q_max( 0.0f, cl_fx_trail_alpha->value ) * ( 0.45f + 0.55f * strength ) * ramp;
		p->drag = 1.5f;
		p->rise = 2.5f;
		spawned++;
	}
}

void SpawnMuzzle( const float *muzzleRendered, const float *dir, bool firstPerson, int attachment, bool large )
{
	const float scale = firstPerson ? ViewmodelScale() : 1.0f;
	const float size = ( large ? 10.0f : 7.0f ) * Q_max( 0.0f, cl_fx_flash_scale->value );
	const float life = Q_max( 0.01f, cl_fx_flash_life->value );
	const float now = FxTime();

	// flash: a burst facing the camera and two flame tongues along the barrel
	FxParticle *p = Alloc( FX_FLASH_STAR );
	p->texture = TEX_STAR0 + gEngfuncs.pfnRandomLong( 0, 1 );
	p->born = now;
	p->life = life;
	VectorCopy( muzzleRendered, p->org );
	VectorCopy( dir, p->dir );
	// the star is a small hot core; the tongues carry the shape
	p->size0 = size * scale * 0.45f * FxRandom( 0.85f, 1.15f );
	p->size1 = p->size0 * 1.25f;
	p->rot = FxRandom( 0.0f, 360.0f );
	p->alpha = 1.0f;
	p->viewAttachment = firstPerson ? attachment : -1;

	for( int k = 0; k < 2; ++k )
	{
		p = Alloc( FX_FLASH_SIDE );
		p->texture = TEX_SIDE0 + k;
		p->born = now;
		p->life = life * 1.2f;
		VectorCopy( muzzleRendered, p->org );
		VectorCopy( dir, p->dir );
		p->length = size * scale * ( large ? 4.2f : 3.0f ) * FxRandom( 0.8f, 1.2f );
		p->size0 = size * scale * 0.55f;
		p->rot = k ? 90.0f : 0.0f; // two crossed cards
		p->alpha = 0.9f;
		p->viewAttachment = firstPerson ? attachment : -1;
	}

	// smoke burst, simulated where the muzzle really is
	vec3_t org;
	if( firstPerson )
		TrueFromRendered( muzzleRendered, org );
	else
		VectorCopy( muzzleRendered, org );
	// sustained fire thins each shot's burst so the cloud does not wall off the view
	const float sinceLast = firstPerson ? now - g_flLastShotTime : 1.0f;
	// a mounted gun fires for seconds on end: thinner still
	const float rapid = sinceLast < 0.3f ? ( g_Turret.mounted ? 0.2f : 0.45f ) : 1.0f;
	const int puffs = (int)(( large ? 4 : 3 ) * rapid * Q_max( 0.0f, cl_fx_smoke_amount->value ) + 0.5f );
	for( int i = 0; i < puffs; ++i )
	{
		p = Alloc( FX_SMOKE );
		p->texture = TEX_SMOKE0 + gEngfuncs.pfnRandomLong( 0, 1 );
		p->born = now;
		p->life = FxRandom( 0.8f, 1.6f );
		// a cone pushed out of the barrel: the leading puffs fly farther
		const float along = FxRandom( 1.0f, 9.0f );
		const float speed = FxRandom( 30.0f, 110.0f );
		for( int a = 0; a < 3; ++a )
		{
			p->org[a] = org[a] + dir[a] * along;
			p->vel[a] = dir[a] * speed + FxRandom( -12.0f, 12.0f );
		}
		p->vel[2] += FxRandom( 4.0f, 12.0f );
		p->size0 = FxRandom( 1.2f, 2.0f ) * ( large ? 1.3f : 1.0f );
		p->size1 = p->size0 * FxRandom( 3.0f, 5.0f );
		p->rot = FxRandom( 0.0f, 360.0f );
		p->rotVel = FxRandom( -40.0f, 40.0f );
		p->alpha = Q_max( 0.0f, cl_fx_smoke_alpha->value ) * FxRandom( 0.7f, 1.0f ) * ( rapid < 1.0f ? 0.6f : 1.0f );
		p->drag = 3.2f;
		p->rise = 7.0f;
	}

	if( firstPerson )
	{
		g_flBarrelHeat = Q_min( 1.0f, g_flBarrelHeat + ( large ? 0.22f : 0.14f ));
		g_flLastShotTime = now;
		g_flNextWispTime = now + 0.12f;
	}
}

// barrel smoke curling off the first-person muzzle after firing
void UpdateWisps( float now, float dt )
{
	g_flBarrelHeat = Q_max( 0.0f, g_flBarrelHeat - dt * 0.22f );
	cl_entity_t *view = gEngfuncs.GetViewModel();
	if( !view || !view->model || g_flBarrelHeat < 0.08f || now < g_flNextWispTime ||
		cl_fx_wisp_amount->value <= 0.0f || g_flLastViewMuzzleTime < 0.0f )
		return;
	g_flNextWispTime = now + 0.05f / Q_max( 0.1f, cl_fx_wisp_amount->value );

	vec3_t org;
	TrueFromRendered( view->attachment[0], org );
	FxParticle *p = Alloc( FX_WISP );
	p->texture = TEX_SMOKE0 + gEngfuncs.pfnRandomLong( 0, 1 );
	p->born = now;
	p->life = FxRandom( 1.4f, 2.4f );
	VectorCopy( org, p->org );
	// slow sideways curl that drifts with time, so successive wisps form a ribbon
	const float curl = now * 1.7f;
	p->vel[0] = cosf( curl ) * 3.0f + FxRandom( -1.5f, 1.5f );
	p->vel[1] = sinf( curl * 1.3f ) * 3.0f + FxRandom( -1.5f, 1.5f );
	p->vel[2] = FxRandom( 10.0f, 18.0f );
	p->size0 = 0.5f;
	p->size1 = FxRandom( 2.0f, 3.5f );
	p->rot = FxRandom( 0.0f, 360.0f );
	p->rotVel = FxRandom( -60.0f, 60.0f );
	p->alpha = Q_max( 0.0f, cl_fx_wisp_alpha->value ) * g_flBarrelHeat;
	p->drag = 0.6f;
	p->rise = 4.0f;
}

void FlushPendingTracers( float now, bool muzzleKnown, const float *muzzleRendered )
{
	for( int i = 0; i < MAX_PENDING; ++i )
	{
		PendingTracer &t = g_Pending[i];
		if( !t.active )
			continue;
		const bool expired = now - t.time > 0.1f;
		if( !muzzleKnown && !expired )
			continue;
		vec3_t start;
		cl_entity_t *view = gEngfuncs.GetViewModel();
		if( muzzleKnown )
			TrueFromRendered( muzzleRendered, start );
		else if( view && view->model && Length( view->attachment[0] ) > 0.0f )
			TrueFromRendered( view->attachment[0], start );
		else
			VectorCopy( t.start, start );
		SpawnTracer( start, t.end );
		if( t.trail > 0.0f )
			SpawnTrail( start, t.end, t.trail );
		t.active = false;
	}
}

// --- blood ------------------------------------------------------------------------

void RandomUnit( float *out )
{
	float len;
	do
	{
		for( int i = 0; i < 3; ++i )
			out[i] = FxRandom( -1.0f, 1.0f );
		len = DotProduct( out, out );
	} while( len > 1.0f || len < 0.01f );
	len = sqrtf( len );
	for( int i = 0; i < 3; ++i )
		out[i] /= len;
}

void BloodTint( int bloodColor, float *rgb, float brighten )
{
	// palette indices: 247 red, 195 yellow (aliens)
	if( bloodColor == 195 )
	{
		rgb[0] = 0.42f; rgb[1] = 0.40f; rgb[2] = 0.05f;
	}
	else
	{
		rgb[0] = 0.45f; rgb[1] = 0.03f; rgb[2] = 0.025f;
	}
	for( int i = 0; i < 3; ++i )
		rgb[i] = Q_min( 1.0f, rgb[i] * brighten );
}

// a burst of droplets around `axis`: spread 0 is a jet, 1 is all around
void SpawnDrops( const float *origin, const float *axis, float spread, float lift, int count,
	float speedLo, float speedHi, float sizeLo, float sizeHi, int bloodColor )
{
	const float speedScale = Q_max( 0.05f, cl_fx_blood_speed->value );
	const float sizeScale = Q_max( 0.05f, cl_fx_blood_size->value );
	for( int k = 0; k < count; ++k )
	{
		FxParticle *p = Alloc( FX_BLOOD_DROP );
		vec3_t r, d;
		RandomUnit( r );
		for( int i = 0; i < 3; ++i )
			d[i] = axis[i] + r[i] * spread;
		d[2] += lift;
		const float len = Length( d );
		if( len < 1e-3f )
			continue;
		const float speed = FxRandom( speedLo, speedHi ) * speedScale;
		VectorCopy( origin, p->org );
		for( int i = 0; i < 3; ++i )
			p->vel[i] = d[i] / len * speed;
		p->born = FxTime() - FxRandom( 0.0f, 0.015f );
		p->life = FxRandom( 0.7f, 1.3f );
		p->size0 = FxRandom( sizeLo, sizeHi ) * 1.7f * sizeScale;
		p->gravity = 650.0f;
		p->drag = FxRandom( 0.6f, 1.6f );
		p->alpha = FxRandom( 0.85f, 1.0f );
		p->texture = TEX_BLOOD_STREAK;
		BloodTint( bloodColor, p->color, FxRandom( 0.8f, 1.25f ));
	}
}

void SpawnMist( const float *origin, const float *vel, float size, float life, int bloodColor )
{
	const float alpha = Q_max( 0.0f, cl_fx_blood_mist->value );
	if( alpha <= 0.0f )
		return;
	FxParticle *p = Alloc( FX_BLOOD_MIST );
	VectorCopy( origin, p->org );
	VectorCopy( vel, p->vel );
	p->born = FxTime();
	p->life = life * FxRandom( 0.8f, 1.2f );
	p->size0 = size * FxRandom( 0.25f, 0.4f );
	p->size1 = size * FxRandom( 0.9f, 1.3f );
	p->rot = FxRandom( 0.0f, 360.0f );
	p->rotVel = FxRandom( -60.0f, 60.0f );
	p->drag = 6.0f;
	p->rise = -12.0f;
	p->alpha = alpha * FxRandom( 0.8f, 1.1f );
	p->texture = TEX_SMOKE0 + gEngfuncs.pfnRandomLong( 0, 1 );
	BloodTint( bloodColor, p->color, 1.5f );
}

void SpawnSplat( const pmtrace_t &tr, const FxParticle &drop )
{
	const float life = Q_max( 0.0f, cl_fx_blood_splat_life->value );
	if( life <= 0.0f )
		return;
	FxParticle *p = Alloc( FX_BLOOD_SPLAT );
	// just off the surface so it does not fight with it
	VectorMA( tr.endpos, 0.15f, tr.plane.normal, p->org );
	VectorCopy( tr.plane.normal, p->dir );
	p->born = FxTime();
	p->life = life * FxRandom( 0.7f, 1.2f );
	p->size0 = drop.size0 * FxRandom( 1.2f, 2.2f );
	p->rot = FxRandom( 0.0f, 360.0f );
	p->alpha = drop.alpha;
	p->texture = TEX_BLOOD_DROP;
	VectorCopy( drop.color, p->color );
}

// --- water -------------------------------------------------------------------------

bool IsLiquid( const float *point )
{
	const int c = gEngfuncs.PM_PointContents( (float *)point, NULL );
	return c == CONTENTS_WATER || c == CONTENTS_SLIME;
}

void SpawnWaterRing( const float *surface, int texture, float size0, float size1, float life, float alpha )
{
	FxParticle *p = Alloc( FX_WATER_RING );
	VectorCopy( surface, p->org );
	p->org[2] += 0.4f;
	p->born = FxTime();
	p->life = life;
	p->size0 = size0;
	p->size1 = size1;
	p->rot = FxRandom( 0.0f, 360.0f );
	p->alpha = alpha;
	p->texture = texture;
}

void SpawnWaterDrops( const float *surface, int count, float spread, float speedLo, float speedHi, float sizeLo, float sizeHi )
{
	for( int k = 0; k < count; ++k )
	{
		FxParticle *p = Alloc( FX_WATER_DROP );
		vec3_t r, d;
		RandomUnit( r );
		d[0] = r[0] * spread;
		d[1] = r[1] * spread;
		d[2] = 1.0f + fabsf( r[2] ) * spread * 0.3f;
		const float len = Length( d );
		const float speed = FxRandom( speedLo, speedHi );
		VectorCopy( surface, p->org );
		p->org[0] += r[0] * sizeHi;
		p->org[1] += r[1] * sizeHi;
		p->org[2] += 1.0f;
		for( int i = 0; i < 3; ++i )
			p->vel[i] = d[i] / len * speed;
		p->born = FxTime() - FxRandom( 0.0f, 0.03f );
		p->life = 2.5f;
		p->size0 = FxRandom( sizeLo, sizeHi );
		p->gravity = 650.0f;
		p->drag = FxRandom( 0.3f, 1.0f );
		p->alpha = FxRandom( 0.45f, 0.7f );
		p->texture = TEX_BLOOD_STREAK;
		const float b = FxRandom( 0.75f, 0.95f );
		p->color[0] = b * 0.92f; p->color[1] = b * 0.96f; p->color[2] = b;
	}
}

void SpawnWaterSpray( const float *surface, float size, float rise, float life, float alpha )
{
	FxParticle *p = Alloc( FX_WATER_SPRAY );
	VectorCopy( surface, p->org );
	p->org[2] += size * 0.4f;
	p->vel[0] = FxRandom( -0.3f, 0.3f ) * rise;
	p->vel[1] = FxRandom( -0.3f, 0.3f ) * rise;
	p->vel[2] = rise;
	p->born = FxTime();
	p->life = life * FxRandom( 0.8f, 1.2f );
	p->size0 = size * 0.35f;
	p->size1 = size;
	p->rot = FxRandom( 0.0f, 360.0f );
	p->rotVel = FxRandom( -40.0f, 40.0f );
	p->drag = 2.5f;
	p->rise = -rise * 1.2f;
	p->alpha = alpha;
	p->texture = TEX_SMOKE0 + gEngfuncs.pfnRandomLong( 0, 1 );
}

// --- drawing ----------------------------------------------------------------------

struct model_s *TextureModel( int texture )
{
	if( texture < 0 || texture >= TEX_COUNT || !g_Textures[texture] )
		return NULL;
	return (struct model_s *)gEngfuncs.GetSpritePointer( g_Textures[texture] );
}

void Card( int texture, const vec3_t c, const vec3_t u, const vec3_t v, float r, float g, float b, float a, int mode )
{
	struct model_s *model = TextureModel( texture );
	if( !model || a <= 0.0f )
		return;
	triangleapi_t *tri = gEngfuncs.pTriAPI;
	tri->RenderMode( mode );
	tri->SpriteTexture( model, 0 );
	tri->Begin( TRI_QUADS );
	tri->Color4fRendermode( r, g, b, a, mode );
	vec3_t p;
	tri->TexCoord2f( 0.0f, 1.0f ); for( int i = 0; i < 3; ++i ) p[i] = c[i] - u[i] - v[i]; tri->Vertex3fv( p );
	tri->TexCoord2f( 1.0f, 1.0f ); for( int i = 0; i < 3; ++i ) p[i] = c[i] + u[i] - v[i]; tri->Vertex3fv( p );
	tri->TexCoord2f( 1.0f, 0.0f ); for( int i = 0; i < 3; ++i ) p[i] = c[i] + u[i] + v[i]; tri->Vertex3fv( p );
	tri->TexCoord2f( 0.0f, 0.0f ); for( int i = 0; i < 3; ++i ) p[i] = c[i] - u[i] + v[i]; tri->Vertex3fv( p );
	tri->End();
}

// card spanning from `from` along `axis` for `length`, turned to face the camera
void AxialCard( int texture, const vec3_t from, const vec3_t axis, float length, float halfWidth, float roll,
	float r, float g, float b, float a, int mode )
{
	vec3_t c, u, v, toCam;
	for( int i = 0; i < 3; ++i )
	{
		c[i] = from[i] + axis[i] * length * 0.5f;
		u[i] = axis[i] * length * 0.5f;
		toCam[i] = v_origin[i] - c[i];
	}
	FxCross( axis, toCam, v );
	const float len = Length( v );
	if( len < 1e-4f )
		return;
	VectorScale( v, halfWidth / len, v );
	if( roll != 0.0f )
	{
		// the second flame card leans out of the camera plane
		vec3_t w;
		FxCross( axis, v, w );
		const float a0 = roll * ( FX_PI / 180.0f ) * 0.5f;
		for( int i = 0; i < 3; ++i )
			v[i] = v[i] * cosf( a0 ) + w[i] * sinf( a0 ) / Q_max( 1e-4f, Length( axis ));
	}
	Card( texture, c, u, v, r, g, b, a, mode );
}

// outputs are float pointers: vec3_t is the Vector class here, and passing it by value
// would fill a copy
float V_Clamp01( float x )
{
	return x < 0.0f ? 0.0f : ( x > 1.0f ? 1.0f : x );
}

void BillboardAxes( float halfSize, float rotDeg, float *u, float *v )
{
	vec3_t f, r, up;
	AngleVectors( v_angles, f, r, up );
	const float a = rotDeg * ( FX_PI / 180.0f );
	const float c = cosf( a ) * halfSize, s = sinf( a ) * halfSize;
	for( int i = 0; i < 3; ++i )
	{
		u[i] = r[i] * c + up[i] * s;
		v[i] = -r[i] * s + up[i] * c;
	}
}

int CompareDepth( const void *a, const void *b )
{
	const FxParticle *pa = *(const FxParticle *const *)a, *pb = *(const FxParticle *const *)b;
	vec3_t da, db;
	VectorSubtract( pa->org, v_origin, da );
	VectorSubtract( pb->org, v_origin, db );
	const float la = DotProduct( da, da ), lb = DotProduct( db, db );
	return la < lb ? 1 : ( la > lb ? -1 : 0 );
}
}

// --- API ----------------------------------------------------------------------------

// fx_impact_test [damage] [kind]: a fake hit on whatever the crosshair is on, without
// hurting it, to look at and tune the blood, wounds and flinch
static void WeaponFx_ImpactTest_f( void )
{
	const int damage = gEngfuncs.Cmd_Argc() > 1 ? atoi( gEngfuncs.Cmd_Argv( 1 )) : 25;
	const int kind = gEngfuncs.Cmd_Argc() > 2 ? atoi( gEngfuncs.Cmd_Argv( 2 )) : 0;
	vec3_t forward, right, up, end;
	AngleVectors( v_angles, forward, right, up );
	VectorMA( v_origin, 2048.0f, forward, end );
	pmtrace_t tr;
	gEngfuncs.pEventAPI->EV_SetUpPlayerPrediction( false, true );
	gEngfuncs.pEventAPI->EV_PushPMStates();
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	// every player solid except ourselves
	gEngfuncs.pEventAPI->EV_SetSolidPlayers( local ? local->index - 1 : -1 );
	gEngfuncs.pEventAPI->EV_SetTraceHull( 2 );
	gEngfuncs.pEventAPI->EV_PlayerTrace( v_origin, end, PM_STUDIO_BOX, -1, &tr );
	gEngfuncs.pEventAPI->EV_PopPMStates();
	const int entity = gEngfuncs.pEventAPI->EV_IndexFromTrace( &tr );
	if( tr.fraction >= 1.0f || entity <= 0 )
	{
		gEngfuncs.Con_Printf( "fx_impact_test: nothing under the crosshair\n" );
		return;
	}
	gEngfuncs.Con_Printf( "fx_impact_test: entity %d at %.1f %.1f %.1f\n", entity, tr.endpos[0], tr.endpos[1], tr.endpos[2] );
	WeaponFx_Impact( entity, tr.endpos, forward, damage, kind, 247 );
}

void WeaponFx_Init( void )
{
	gEngfuncs.pfnAddCommand( "fx_impact_test", WeaponFx_ImpactTest_f );
	cl_fx_trace = CVAR_CREATE( "cl_fx_trace", "0", 0 );
	cl_fx_enable = CVAR_CREATE( "cl_fx_enable", "1", FCVAR_ARCHIVE );
	cl_fx_flash_scale = CVAR_CREATE( "cl_fx_flash_scale", "1", FCVAR_ARCHIVE );
	cl_fx_flash_life = CVAR_CREATE( "cl_fx_flash_life", "0.06", FCVAR_ARCHIVE );
	cl_fx_flash_brightness = CVAR_CREATE( "cl_fx_flash_brightness", "1.5", FCVAR_ARCHIVE );
	cl_fx_smoke_amount = CVAR_CREATE( "cl_fx_smoke_amount", "1", FCVAR_ARCHIVE );
	cl_fx_smoke_alpha = CVAR_CREATE( "cl_fx_smoke_alpha", "0.55", FCVAR_ARCHIVE );
	cl_fx_wisp_amount = CVAR_CREATE( "cl_fx_wisp_amount", "1", FCVAR_ARCHIVE );
	cl_fx_wisp_alpha = CVAR_CREATE( "cl_fx_wisp_alpha", "0.3", FCVAR_ARCHIVE );
	cl_fx_smoke_glow = CVAR_CREATE( "cl_fx_smoke_glow", "0.06", FCVAR_ARCHIVE );
	cl_fx_tracer_speed = CVAR_CREATE( "cl_fx_tracer_speed", "7000", FCVAR_ARCHIVE );
	cl_fx_tracer_length = CVAR_CREATE( "cl_fx_tracer_length", "220", FCVAR_ARCHIVE );
	cl_fx_tracer_width = CVAR_CREATE( "cl_fx_tracer_width", "0.9", FCVAR_ARCHIVE );
	cl_fx_tracer_brightness = CVAR_CREATE( "cl_fx_tracer_brightness", "1", FCVAR_ARCHIVE );
	cl_fx_tracer_skip = CVAR_CREATE( "cl_fx_tracer_skip", "40", FCVAR_ARCHIVE );
	cl_fx_blood = CVAR_CREATE( "cl_fx_blood", "1", FCVAR_ARCHIVE );
	cl_fx_blood_size = CVAR_CREATE( "cl_fx_blood_size", "1", FCVAR_ARCHIVE );
	cl_fx_blood_speed = CVAR_CREATE( "cl_fx_blood_speed", "1", FCVAR_ARCHIVE );
	cl_fx_blood_mist = CVAR_CREATE( "cl_fx_blood_mist", "0.7", FCVAR_ARCHIVE );
	cl_fx_blood_splat_life = CVAR_CREATE( "cl_fx_blood_splat_life", "6", FCVAR_ARCHIVE );
	cl_fx_blood_glow = CVAR_CREATE( "cl_fx_blood_glow", "0.25", FCVAR_ARCHIVE );
	cl_fx_trail = CVAR_CREATE( "cl_fx_trail", "1", FCVAR_ARCHIVE );
	cl_fx_trail_alpha = CVAR_CREATE( "cl_fx_trail_alpha", "0.3", FCVAR_ARCHIVE );
	cl_fx_trail_life = CVAR_CREATE( "cl_fx_trail_life", "1", FCVAR_ARCHIVE );
	cl_fx_trail_follow = CVAR_CREATE( "cl_fx_trail_follow", "1", FCVAR_ARCHIVE );
	cl_fx_trail_lag = CVAR_CREATE( "cl_fx_trail_lag", "-1", FCVAR_ARCHIVE );
	cl_fx_trail_delay = CVAR_CREATE( "cl_fx_trail_delay", "0", FCVAR_ARCHIVE );
	cl_fx_trail_start = CVAR_CREATE( "cl_fx_trail_start", "64", FCVAR_ARCHIVE );
}

void WeaponFx_VidInit( void )
{
	for( int i = 0; i < TEX_COUNT; ++i )
		g_Textures[i] = SPR_Load( g_TexturePaths[i] );
	WeaponFx_Reset();
}

void WeaponFx_Reset( void )
{
	memset( g_Fx, 0, sizeof( g_Fx ));
	memset( g_Pending, 0, sizeof( g_Pending ));
	g_flBarrelHeat = 0.0f;
	g_flLastShotTime = g_flLastViewMuzzleTime = g_flLastFrameTime = -1.0f;
}

bool WeaponFx_MuzzleEvent( const cl_entity_t *entity, int attachment, int options )
{
	if( !entity || attachment < 0 || attachment > 3 )
		return false;
	const bool firstPerson = entity == gEngfuncs.GetViewModel();
	const float now = FxTime();
	if( firstPerson )
	{
		VectorCopy( entity->attachment[attachment], g_vecLastViewMuzzle );
		g_flLastViewMuzzleTime = now;
		FlushPendingTracers( now, true, g_vecLastViewMuzzle );
	}
	if( !cl_fx_enable->value )
		return false;

	vec3_t dir, r, u;
	if( firstPerson )
		AngleVectors( v_angles, dir, r, u );
	else
	{
		vec3_t angles = { entity->angles[0], entity->angles[1], entity->angles[2] };
		AngleVectors( angles, dir, r, u );
	}
	// options: tens digit is the classic size class (1 pistol, 2 rifle and shotgun)
	SpawnMuzzle( entity->attachment[attachment], dir, firstPerson, attachment, ( options / 10 ) >= 2 );
	return true;
}

void WeaponFx_Trail( const float *start, const float *end, float strength )
{
	if( !cl_fx_enable->value )
		return;
	// the local player's tracer waits for the muzzle flash: the smoke leaves with it
	for( int i = 0; i < MAX_PENDING; ++i )
	{
		PendingTracer &t = g_Pending[i];
		if( t.active && t.trail <= 0.0f && fabsf( t.end[0] - end[0] ) < 1.0f && fabsf( t.end[1] - end[1] ) < 1.0f &&
			fabsf( t.end[2] - end[2] ) < 1.0f )
		{
			t.trail = strength;
			return;
		}
	}
	SpawnTrail( start, end, strength );
}

// cl_fx_trace 1: effects in the console, for tests
static void TraceFx( const char *what, const float *at )
{
	if( cl_fx_trace->value )
		gEngfuncs.Con_Printf( "FX %s %.0f %.0f %.0f\n", what, at[0], at[1], at[2] );
}

void WeaponFx_Tracer( int shooter, const float *start, const float *end )
{
	TraceFx( "tracer", end );
	cl_entity_t *local = gEngfuncs.GetLocalPlayer();
	const bool firstPerson = local && shooter == local->index && !CL_IsThirdPerson();
	if( !firstPerson )
	{
		SpawnTracer( start, end );
		return;
	}
	const float now = FxTime();
	// the flash may already have fired this frame
	if( g_flLastViewMuzzleTime >= 0.0f && now - g_flLastViewMuzzleTime < 0.03f )
	{
		vec3_t muzzle;
		TrueFromRendered( g_vecLastViewMuzzle, muzzle );
		SpawnTracer( muzzle, end );
		return;
	}
	for( int i = 0; i < MAX_PENDING; ++i )
	{
		if( !g_Pending[i].active )
		{
			g_Pending[i].active = true;
			g_Pending[i].time = now;
			g_Pending[i].trail = 0.0f;
			VectorCopy( start, g_Pending[i].start );
			VectorCopy( end, g_Pending[i].end );
			return;
		}
	}
	SpawnTracer( start, end );
}

// strength: ~0.3 a bullet, 1 a body, 3 an explosion
void WeaponFx_WaterSplash( const float *surface, float strength, bool sound )
{
	TraceFx( "splash", surface );
	if( !cl_fx_enable->value )
		return;
	strength = Q_max( 0.1f, Q_min( 4.0f, strength ));
	const float k = sqrtf( strength );
	// a crown of droplets, a white burst, then rings and foam spreading out
	SpawnWaterDrops( surface, (int)( 6 + 26 * strength ), 0.45f, 90.0f * k, 260.0f * k, 0.5f + 0.3f * k, 0.9f + 0.6f * k );
	SpawnWaterDrops( surface, (int)( 3 + 6 * strength ), 0.12f, 200.0f * k, 380.0f * k, 0.6f, 1.2f );
	for( int i = 0; i < 1 + (int)( strength * 2.0f ); ++i )
		SpawnWaterSpray( surface, 10.0f * k + FxRandom( 0.0f, 6.0f ), 60.0f * k + FxRandom( 0.0f, 40.0f ), 0.5f + 0.25f * k, 0.35f );
	if( strength < 1.0f )
	{
		// a bullet: a thin white spout jumping out of the water
		for( int i = 0; i < 4; ++i )
		{
			vec3_t c = { surface[0], surface[1], surface[2] + 3.0f + i * 5.0f };
			SpawnWaterSpray( c, 3.0f + i * 1.2f, 9.0f + i * 3.0f, 0.35f + i * 0.08f, 0.55f - i * 0.08f );
		}
	}
	if( strength >= 2.0f )
	{
		// an explosion lifts a column
		for( int i = 0; i < 6; ++i )
		{
			vec3_t c = { surface[0], surface[1], surface[2] + i * 14.0f };
			SpawnWaterSpray( c, 30.0f + i * 6.0f, 160.0f + i * 50.0f, 1.4f, 0.4f );
		}
	}
	SpawnWaterRing( surface, TEX_WATER_RING, 2.0f * k, 26.0f * k, 1.1f + 0.4f * k, 0.55f );
	if( strength >= 0.8f )
		SpawnWaterRing( surface, TEX_WATER_RING, 1.0f * k, 44.0f * k, 2.0f + 0.5f * k, 0.35f );
	SpawnWaterRing( surface, TEX_WATER_FOAM, 4.0f * k, 14.0f * k, 1.6f * k, 0.6f );

	if( sound )
	{
		char sample[64];
		if( strength >= 2.0f )
			snprintf( sample, sizeof( sample ), "water/blast%d.wav", gEngfuncs.pfnRandomLong( 1, 2 ));
		else if( strength >= 0.6f )
			snprintf( sample, sizeof( sample ), "water/body%d.wav", gEngfuncs.pfnRandomLong( 1, 3 ));
		else
			snprintf( sample, sizeof( sample ), "water/bullet%d.wav", gEngfuncs.pfnRandomLong( 1, 4 ));
		const float vol = Q_min( 1.0f, 0.45f + 0.3f * strength );
		gEngfuncs.pEventAPI->EV_PlaySound( 0, (float *)surface, CHAN_AUTO, sample, vol,
			strength >= 2.0f ? 0.5f : ATTN_NORM, 0, gEngfuncs.pfnRandomLong( 92, 108 ));
	}
}

void WeaponFx_Impact( int entity, const float *point, const float *dir, int damage, int kind, int bloodColor )
{
	TraceFx( "blood", point );
	enum { KIND_BULLET, KIND_SLASH, KIND_CLUB, KIND_BLAST, KIND_SPRAY };
	vec3_t d = { dir[0], dir[1], dir[2] };
	if( VectorNormalize( d ) < 0.01f )
		return;

	// the wound and the flinch are the renderer's (gl_wounds.c); only red blood opens flesh
	if( entity > 0 && kind != KIND_SPRAY )
	{
		char command[192];
		snprintf( command, sizeof( command ), "r_impact %d %.1f %.1f %.1f %.3f %.3f %.3f %d %d\n",
			entity, point[0], point[1], point[2], d[0], d[1], d[2], damage, kind | ( bloodColor == 195 ? 16 : 0 ));
		gEngfuncs.pfnClientCmd( command );
	}

	if( !cl_fx_enable->value || cl_fx_blood->value <= 0.0f )
		return;
	const float amount = cl_fx_blood->value;

	// a gush with no hit behind it (severed limbs, killing blows): damage is the old blood amount
	if( kind == KIND_SPRAY )
	{
		const float g = Q_min( 2.0f, Q_max( 0.4f, damage / 60.0f ));
		vec3_t v;
		SpawnDrops( point, d, 0.45f, 0.15f, (int)(( 5.0f + 8.0f * g ) * amount + 0.5f ),
			70.0f * g, 200.0f * g, 0.4f, 1.0f, bloodColor );
		VectorScale( d, 30.0f, v );
		SpawnMist( point, v, 8.0f * sqrtf( g ), 0.5f, bloodColor );
		return;
	}
	// light rounds and melee still throw a proper spray; damage only adds on top
	const float s = Q_min( 2.5f, 0.9f + damage / 50.0f );
	const float big = sqrtf( s );
	vec3_t back, entry, exitPoint, v;
	VectorScale( d, -1.0f, back );
	VectorMA( point, -1.0f, d, entry );
	VectorMA( point, 6.0f, d, exitPoint );

	// splash back off the entry hole
	SpawnDrops( entry, back, kind == KIND_CLUB ? 1.1f : 0.85f, 0.35f, (int)(( 3.0f + 3.0f * s ) * amount + 0.5f ),
		50.0f * big, 140.0f * big, 0.35f, 0.8f, bloodColor );
	VectorScale( back, 25.0f, v );
	SpawnMist( entry, v, 10.0f * big, 0.5f, bloodColor );
	SpawnMist( entry, v, 6.0f * big, 0.35f, bloodColor );

	if( kind == KIND_BULLET || kind == KIND_BLAST )
	{
		// the round carries a jet out of the far side: the meaty part of a hit
		SpawnDrops( exitPoint, d, kind == KIND_BLAST ? 0.9f : 0.32f, 0.1f, (int)(( 4.0f + 5.0f * s ) * amount + 0.5f ),
			160.0f * big, 380.0f * big, 0.45f, 1.0f, bloodColor );
		VectorScale( d, 70.0f, v );
		SpawnMist( exitPoint, v, 13.0f * big, 0.6f, bloodColor );
	}
	else if( kind == KIND_SLASH )
	{
		// a blade throws a wide fan
		SpawnDrops( point, back, 1.4f, 0.5f, (int)(( 4.0f + 3.0f * s ) * amount + 0.5f ),
			90.0f, 220.0f, 0.4f, 0.9f, bloodColor );
	}

	// heavy hits tear out bits
	if( damage >= 45 )
		SpawnDrops( exitPoint, d, 0.6f, 0.4f, (int)( 2.0f * amount + 0.5f ) + ( damage >= 80 ? 2 : 0 ),
			120.0f, 260.0f, 1.2f, 2.0f, bloodColor );
}

static void WeaponFx_DrawInner( void );
// cl_fx_profile 1: particle CPU time and count, printed every 2 seconds
void WeaponFx_Draw( void )
{
	static cvar_t *profile;
	static double total, peak, next;
	static int frames, live;
	if( !profile )
		profile = CVAR_CREATE( "cl_fx_profile", "0", 0 );
	if( !profile->value )
	{
		WeaponFx_DrawInner();
		return;
	}
	const auto start = std::chrono::steady_clock::now();
	WeaponFx_DrawInner();
	const double ms = std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - start ).count();
	total += ms; peak = Q_max( peak, ms ); frames++;
	for( int i = 0; i < MAX_FX; ++i )
		if( g_Fx[i].active ) live++;
	const double now = gEngfuncs.GetClientTime();
	if( now >= next && frames > 0 )
	{
		gEngfuncs.Con_Printf( "fx profile, %d frames: avg %.2f ms, peak %.2f ms, %d particles\n", frames, total / frames, peak, live / frames );
		total = peak = 0.0; frames = live = 0; next = now + 2.0;
	}
}

static void WeaponFx_DrawInner( void )
{
	const float now = FxTime();
	float dt = g_flLastFrameTime < 0.0f ? 0.0f : now - g_flLastFrameTime;
	if( dt < 0.0f || dt > 0.25f )
		dt = 0.0f;
	g_flLastFrameTime = now;

	FlushPendingTracers( now, false, NULL );
	UpdateWisps( now, dt );

	cl_entity_t *view = gEngfuncs.GetViewModel();
	FxParticle *smoke[MAX_FX];
	int smokeCount = 0;
	extern float g_flWeaponAimBlend;

	gEngfuncs.pTriAPI->CullFace( TRI_NONE );
	const float flashBright = Q_max( 0.0f, cl_fx_flash_brightness->value );
	const float tracerBright = Q_max( 0.0f, cl_fx_tracer_brightness->value );
	for( int i = 0; i < MAX_FX; ++i )
	{
		FxParticle *p = &g_Fx[i];
		if( !p->active )
			continue;
		const float age = now - p->born;
		if( age < 0.0f && p->kind == FX_TRAIL )
			continue; // the round hasn't got there yet
		if( age < 0.0f || age > p->life )
		{
			p->active = false;
			continue;
		}
		const float t = age / p->life;

		// first-person flashes stay on the rendered muzzle as the gun moves
		if( p->viewAttachment >= 0 && view && view->model )
			VectorCopy( view->attachment[p->viewAttachment], p->org );

		switch( p->kind )
		{
		case FX_FLASH_STAR:
		{
			vec3_t u, v, c;
			const float size = p->size0 + ( p->size1 - p->size0 ) * t;
			BillboardAxes( size, p->rot, u, v );
			VectorMA( p->org, size * 0.3f, p->dir, c );
			// brightness above 1 stacks additive passes
			for( float a = ( 1.0f - t ) * p->alpha * flashBright; a > 0.01f; a -= 1.0f )
				Card( p->texture, c, u, v, 1.0f, 0.9f, 0.75f, Q_min( 1.0f, a ), kRenderTransAdd );
			break;
		}
		case FX_FLASH_SIDE:
		{
			for( float a = ( 1.0f - t * t ) * p->alpha * flashBright; a > 0.01f; a -= 1.0f )
				AxialCard( p->texture, p->org, p->dir, p->length * ( 0.8f + 0.4f * t ), p->size0, p->rot,
					1.0f, 0.85f, 0.65f, Q_min( 1.0f, a ), kRenderTransAdd );
			break;
		}
		case FX_SMOKE:
		case FX_WISP:
		case FX_TRAIL:
		{
			const float damp = expf( -p->drag * dt );
			for( int a = 0; a < 3; ++a )
			{
				p->vel[a] *= damp;
				p->org[a] += p->vel[a] * dt;
			}
			p->vel[2] += p->rise * dt;
			p->rot += p->rotVel * dt;
			smoke[smokeCount++] = p;
			break;
		}
		case FX_BLOOD_DROP:
		{
			vec3_t next;
			const float damp = expf( -p->drag * dt );
			for( int a = 0; a < 3; ++a )
				p->vel[a] *= damp;
			p->vel[2] -= p->gravity * dt;
			VectorMA( p->org, dt, p->vel, next );
			if( dt > 0.0f )
			{
				pmtrace_t tr;
				gEngfuncs.pEventAPI->EV_SetTraceHull( 2 );
				gEngfuncs.pEventAPI->EV_PlayerTrace( p->org, next, PM_WORLD_ONLY, -1, &tr );
				if( tr.fraction < 1.0f && !tr.startsolid )
				{
					// landed: leaves a small flat splat
					if( FxRandom( 0.0f, 1.0f ) < 0.6f )
						SpawnSplat( tr, *p );
					p->active = false;
					break;
				}
			}
			VectorCopy( next, p->org );
			smoke[smokeCount++] = p;
			break;
		}
		case FX_BLOOD_MIST:
		{
			const float damp = expf( -p->drag * dt );
			for( int a = 0; a < 3; ++a )
			{
				p->vel[a] *= damp;
				p->org[a] += p->vel[a] * dt;
			}
			p->vel[2] += p->rise * dt;
			p->rot += p->rotVel * dt;
			smoke[smokeCount++] = p;
			break;
		}
		case FX_BLOOD_SPLAT:
		case FX_WATER_RING:
			smoke[smokeCount++] = p;
			break;
		case FX_WATER_DROP:
		{
			vec3_t next;
			const float damp = expf( -p->drag * dt );
			for( int a = 0; a < 3; ++a )
				p->vel[a] *= damp;
			p->vel[2] -= p->gravity * dt;
			VectorMA( p->org, dt, p->vel, next );
			if( dt > 0.0f && p->vel[2] < 0.0f )
			{
				// back into the water (or onto the bank)
				if( IsLiquid( next ))
				{
					if( FxRandom( 0.0f, 1.0f ) < 0.25f )
						SpawnWaterRing( p->org, TEX_WATER_RING, 0.5f, 5.0f, 0.6f, 0.3f );
					p->active = false;
					break;
				}
				pmtrace_t tr;
				gEngfuncs.pEventAPI->EV_SetTraceHull( 2 );
				gEngfuncs.pEventAPI->EV_PlayerTrace( p->org, next, PM_WORLD_ONLY, -1, &tr );
				if( tr.fraction < 1.0f && !tr.startsolid )
				{
					p->active = false;
					break;
				}
			}
			VectorCopy( next, p->org );
			smoke[smokeCount++] = p;
			break;
		}
		case FX_WATER_SPRAY:
		{
			const float damp = expf( -p->drag * dt );
			for( int a = 0; a < 3; ++a )
			{
				p->vel[a] *= damp;
				p->org[a] += p->vel[a] * dt;
			}
			p->vel[2] += p->rise * dt;
			p->rot += p->rotVel * dt;
			smoke[smokeCount++] = p;
			break;
		}
		case FX_TRACER:
		{
			// a short glowing streak flying from the muzzle to the impact
			vec3_t total;
			VectorSubtract( p->end, p->org, total );
			const float distance = Length( total );
			const float head = Q_min( distance, age * p->speed );
			const float tail = Q_max( Q_max( 0.0f, cl_fx_tracer_skip->value ), head - p->length );
			if( head <= tail + 1.0f )
				break;
			vec3_t from, headPos, toHead;
			VectorMA( p->org, tail, p->dir, from );
			VectorMA( p->org, head, p->dir, headPos );
			// close to the eye a card reads as a plane: fade it out there
			VectorSubtract( headPos, v_origin, toHead );
			const float nearFade = V_Clamp01(( Length( toHead ) - 24.0f ) / 48.0f );
			// impact reached: the streak drains into the hit point
			const float drain = head >= distance ? V_Clamp01( 1.0f - ( age - distance / p->speed ) / 0.05f ) : 1.0f;
			const float bright = tracerBright * nearFade * drain;
			if( bright <= 0.01f )
				break;
			// a wide dim halo around a thin hot core
			AxialCard( p->texture, from, p->dir, head - tail, p->size0 * 2.6f, 0.0f,
				1.0f, 0.55f, 0.25f, Q_min( 1.0f, 0.3f * bright ), kRenderTransAdd );
			for( float a = bright; a > 0.01f; a -= 1.0f )
				AxialCard( p->texture, from, p->dir, head - tail, p->size0, 0.0f,
					1.0f, 0.85f, 0.65f, Q_min( 1.0f, a ), kRenderTransAdd );
			// a round hot point at the head carries the shape when seen end-on
			vec3_t gu, gv;
			BillboardAxes( p->size0 * 3.2f, p->rot, gu, gv );
			Card( TEX_GLOW, headPos, gu, gv, 1.0f, 0.8f, 0.55f, Q_min( 1.0f, 0.8f * bright ), kRenderTransAdd );
			break;
		}
		}
	}

	// lit smoke and blood, back to front
	const float bloodGlow = Q_max( 0.0f, cl_fx_blood_glow->value );
	qsort( smoke, smokeCount, sizeof( smoke[0] ), CompareDepth );
	for( int i = 0; i < smokeCount; ++i )
	{
		FxParticle *p = smoke[i];
		const float t = ( now - p->born ) / p->life;
		if( p->kind == FX_BLOOD_DROP )
		{
			const float speed = Length( p->vel );
			const float a = p->alpha * Q_min( 1.0f, ( 1.0f - t ) * 4.0f );
			if( speed > 40.0f )
			{
				// stretched along its flight: a streak with a round head
				vec3_t axis, from;
				VectorScale( p->vel, 1.0f / speed, axis );
				const float length = Q_min( 12.0f, Q_max( p->size0 * 2.5f, speed * 0.025f ));
				VectorMA( p->org, -length, axis, from );
				AxialCard( TEX_BLOOD_STREAK, from, axis, length, p->size0, 0.0f,
					p->color[0], p->color[1], p->color[2], a, kRenderTransAlpha );
				if( bloodGlow > 0.0f )
					AxialCard( TEX_BLOOD_STREAK, from, axis, length, p->size0, 0.0f,
						1.0f, 0.12f, 0.08f, Q_min( 1.0f, a * bloodGlow ), kRenderTransAdd );
			}
			else
			{
				vec3_t u, v;
				BillboardAxes( p->size0, p->rot, u, v );
				Card( TEX_BLOOD_DROP, p->org, u, v, p->color[0], p->color[1], p->color[2], a, kRenderTransAlpha );
				if( bloodGlow > 0.0f )
					Card( TEX_BLOOD_DROP, p->org, u, v, 1.0f, 0.12f, 0.08f, Q_min( 1.0f, a * bloodGlow ), kRenderTransAdd );
			}
			continue;
		}
		if( p->kind == FX_BLOOD_MIST )
		{
			const float grow = 1.0f - ( 1.0f - t ) * ( 1.0f - t );
			vec3_t u, v;
			BillboardAxes( p->size0 + ( p->size1 - p->size0 ) * grow, p->rot, u, v );
			const float a = p->alpha * Q_min( 1.0f, t * 12.0f ) * powf( 1.0f - t, 1.4f );
			Card( p->texture, p->org, u, v, p->color[0], p->color[1], p->color[2], a, kRenderTransAlpha );
			if( bloodGlow > 0.0f )
				Card( p->texture, p->org, u, v, 1.0f, 0.12f, 0.08f, Q_min( 1.0f, a * bloodGlow * 0.5f ), kRenderTransAdd );
			continue;
		}
		if( p->kind == FX_BLOOD_SPLAT )
		{
			// flat on the surface it landed on; spreads a little, then dries away
			vec3_t t1, t2, ref = { 0.0f, 0.0f, 1.0f };
			if( fabsf( p->dir[2] ) > 0.9f )
			{
				ref[0] = 1.0f;
				ref[2] = 0.0f;
			}
			FxCross( p->dir, ref, t1 );
			VectorNormalize( t1 );
			FxCross( p->dir, t1, t2 );
			const float age = now - p->born;
			const float size = p->size0 * ( 0.6f + 0.4f * Q_min( 1.0f, age / 0.1f ));
			const float ang = p->rot * ( FX_PI / 180.0f );
			vec3_t u, v;
			for( int a = 0; a < 3; ++a )
			{
				u[a] = ( t1[a] * cosf( ang ) + t2[a] * sinf( ang )) * size;
				v[a] = ( -t1[a] * sinf( ang ) + t2[a] * cosf( ang )) * size;
			}
			const float a = p->alpha * Q_min( 1.0f, ( 1.0f - t ) / 0.4f );
			Card( TEX_BLOOD_DROP, p->org, u, v, p->color[0] * 0.8f, p->color[1] * 0.8f, p->color[2] * 0.8f, a, kRenderTransAlpha );
			continue;
		}
		if( p->kind == FX_WATER_DROP )
		{
			const float speed = Length( p->vel );
			const float a = p->alpha;
			vec3_t axis, from;
			if( speed > 1.0f )
				VectorScale( p->vel, 1.0f / speed, axis );
			else
			{ axis[0] = 0.0f; axis[1] = 0.0f; axis[2] = 1.0f; }
			const float length = Q_min( 10.0f, Q_max( p->size0 * 2.0f, speed * 0.02f ));
			VectorMA( p->org, -length, axis, from );
			AxialCard( TEX_BLOOD_STREAK, from, axis, length, p->size0, 0.0f,
				p->color[0], p->color[1], p->color[2], a, kRenderTransAlpha );
			// a faint glint so drops read against dark water
			AxialCard( TEX_BLOOD_STREAK, from, axis, length, p->size0 * 0.6f, 0.0f,
				0.8f, 0.85f, 0.9f, a * 0.4f, kRenderTransAdd );
			continue;
		}
		if( p->kind == FX_WATER_RING )
		{
			// flat on the water, spreading and thinning out
			const float grow = 1.0f - ( 1.0f - t ) * ( 1.0f - t ) * ( 1.0f - t );
			const float size = p->size0 + ( p->size1 - p->size0 ) * grow;
			const float ang = p->rot * ( FX_PI / 180.0f );
			vec3_t u = { cosf( ang ) * size, sinf( ang ) * size, 0.0f };
			vec3_t v = { -sinf( ang ) * size, cosf( ang ) * size, 0.0f };
			vec3_t toEye;
			VectorSubtract( p->org, v_origin, toEye );
			// your own splash: no sheet across the screen
			const float nearFade = V_Clamp01(( Length( toEye ) - 24.0f ) / 48.0f );
			const float a = p->alpha * nearFade * Q_min( 1.0f, t * 20.0f ) * powf( 1.0f - t, 1.6f );
			Card( p->texture, p->org, u, v, 0.85f, 0.88f, 0.9f, a, kRenderTransAlpha );
			continue;
		}
		if( p->kind == FX_WATER_SPRAY )
		{
			const float grow = 1.0f - ( 1.0f - t ) * ( 1.0f - t );
			vec3_t u, v;
			BillboardAxes( p->size0 + ( p->size1 - p->size0 ) * grow, p->rot, u, v );
			vec3_t toEye;
			VectorSubtract( p->org, v_origin, toEye );
			const float nearFade = V_Clamp01(( Length( toEye ) - 32.0f ) / 64.0f );
			const float a = p->alpha * nearFade * Q_min( 1.0f, t * 15.0f ) * powf( 1.0f - t, 1.4f );
			Card( p->texture, p->org, u, v, 0.88f, 0.9f, 0.93f, a, kRenderTransAlpha );
			// self-lit a little: splashes read in the dark too
			Card( p->texture, p->org, u, v, 0.7f, 0.75f, 0.8f, Q_min( 1.0f, a * 0.32f ), kRenderTransAdd );
			continue;
		}
		if( p->kind == FX_TRAIL )
		{
			const float grow = 1.0f - ( 1.0f - t ) * ( 1.0f - t );
			vec3_t u, v;
			BillboardAxes( p->size0 + ( p->size1 - p->size0 ) * grow, p->rot, u, v );
			const float a = p->alpha * Q_min( 1.0f, t * 25.0f ) * powf( 1.0f - t, 1.3f ) * ( 1.0f - 0.4f * g_flWeaponAimBlend );
			Card( p->texture, p->org, u, v, 0.9f, 0.9f, 0.88f, a, kRenderTransAlpha );
			const float glow = Q_max( 0.0f, cl_fx_smoke_glow->value ) * a;
			if( glow > 0.003f )
				Card( p->texture, p->org, u, v, 0.8f, 0.82f, 0.85f, Q_min( 1.0f, glow ), kRenderTransAdd );
			continue;
		}
		const float grow = 1.0f - ( 1.0f - t ) * ( 1.0f - t );
		vec3_t u, v;
		BillboardAxes( p->size0 + ( p->size1 - p->size0 ) * grow, p->rot, u, v );
		// quick fade in, hold, long fade out
		// aiming looks through the smoke: keep it thinner in the sight line
		const float a = p->alpha * Q_min( 1.0f, t * 10.0f ) * powf( 1.0f - t, 1.5f ) * ( 1.0f - 0.5f * ( g_Turret.mounted ? 1.0f : g_flWeaponAimBlend ));
		Card( p->texture, p->org, u, v, 0.95f, 0.94f, 0.92f, a, kRenderTransAlpha );
		// the young burst is lit by the flame, then a faint pale scatter layer
		const float age = now - p->born;
		const float flameLit = p->kind == FX_SMOKE ? Q_max( 0.0f, 1.0f - age / 0.12f ) : 0.0f;
		if( flameLit > 0.0f )
			Card( p->texture, p->org, u, v, 1.0f, 0.62f, 0.3f, Q_min( 1.0f, 0.6f * flameLit * p->alpha ), kRenderTransAdd );
		const float glow = Q_max( 0.0f, cl_fx_smoke_glow->value ) * a;
		if( glow > 0.003f )
			Card( p->texture, p->org, u, v, 0.85f, 0.85f, 0.85f, Q_min( 1.0f, glow ), kRenderTransAdd );
	}
	gEngfuncs.pTriAPI->RenderMode( kRenderNormal );
	gEngfuncs.pTriAPI->CullFace( TRI_FRONT );
}
