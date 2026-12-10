// They Hunger Redux weapon effects, see weapon_fx.h.

#include "hud.h"
#include "cl_util.h"
#include "const.h"
#include "entity_state.h"
#include "cl_entity.h"
#include "triangleapi.h"
#include "r_efx.h"
#include "weapon_fx.h"

#include <math.h>
#include <string.h>
#include <stdlib.h>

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
	FX_TRACER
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
};

struct PendingTracer
{
	bool active;
	float time;
	vec3_t start, end;
};

const int MAX_FX = 384;
const int MAX_PENDING = 16;
FxParticle g_Fx[MAX_FX];
PendingTracer g_Pending[MAX_PENDING];

enum FxTexture { TEX_STAR0, TEX_STAR1, TEX_SIDE0, TEX_SIDE1, TEX_SMOKE0, TEX_SMOKE1, TEX_TRACER, TEX_GLOW, TEX_COUNT };
const char *const g_TexturePaths[TEX_COUNT] =
{
	"sprites/fx/flash_star0.png", "sprites/fx/flash_star1.png",
	"sprites/fx/flash_side0.png", "sprites/fx/flash_side1.png",
	"sprites/fx/smoke0.png", "sprites/fx/smoke1.png",
	"sprites/fx/tracer.png", "sprites/fx/glow.png"
};
HSPRITE g_Textures[TEX_COUNT];

cvar_t *cl_fx_enable;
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
cvar_t *cl_fx_tracer_width;
cvar_t *cl_fx_tracer_brightness;
cvar_t *cl_fx_tracer_skip;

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
	const float rapid = sinceLast < 0.3f ? 0.45f : 1.0f;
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
		t.active = false;
	}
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

void WeaponFx_Init( void )
{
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

void WeaponFx_Tracer( int shooter, const float *start, const float *end )
{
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
			VectorCopy( start, g_Pending[i].start );
			VectorCopy( end, g_Pending[i].end );
			return;
		}
	}
	SpawnTracer( start, end );
}

void WeaponFx_Draw( void )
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

	gEngfuncs.pTriAPI->CullFace( TRI_NONE );
	const float flashBright = Q_max( 0.0f, cl_fx_flash_brightness->value );
	const float tracerBright = Q_max( 0.0f, cl_fx_tracer_brightness->value );
	for( int i = 0; i < MAX_FX; ++i )
	{
		FxParticle *p = &g_Fx[i];
		if( !p->active )
			continue;
		const float age = now - p->born;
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

	// lit smoke, back to front
	qsort( smoke, smokeCount, sizeof( smoke[0] ), CompareDepth );
	for( int i = 0; i < smokeCount; ++i )
	{
		FxParticle *p = smoke[i];
		const float t = ( now - p->born ) / p->life;
		const float grow = 1.0f - ( 1.0f - t ) * ( 1.0f - t );
		vec3_t u, v;
		BillboardAxes( p->size0 + ( p->size1 - p->size0 ) * grow, p->rot, u, v );
		// quick fade in, hold, long fade out
		// aiming looks through the smoke: keep it thinner in the sight line
		extern float g_flWeaponAimBlend;
		const float a = p->alpha * Q_min( 1.0f, t * 10.0f ) * powf( 1.0f - t, 1.5f ) * ( 1.0f - 0.5f * g_flWeaponAimBlend );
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
