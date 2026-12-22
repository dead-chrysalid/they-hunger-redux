// Mounted gun (player-controlled func_tank), client side: the server's state
// message and the view clamp. The crosshair is drawn by CHudAmmo.

#include "hud.h"
#include "cl_util.h"
#include "parsemsg.h"
#include "turret_shared.h"
#include "turret_hud.h"

#include <math.h>

TurretClientState g_Turret;

static float g_flMountTime = -100.0f;
static float g_flDismountTime = -100.0f;
static float g_vecLastEye[3];
static const float TURRET_BLEND_TIME = 0.3f;

// the parent's yaw and its frame (a train the gun rides on)
static bool ParentFrame( float *origin, float *angles )
{
	if( !g_Turret.parent )
		return false;
	cl_entity_t *parent = gEngfuncs.GetEntityByIndex( g_Turret.parent );
	if( !parent || !parent->model )
		return false;
	VectorCopy( parent->origin, origin );
	VectorCopy( parent->angles, angles );
	return true;
}

static void TurretPivot( float *out, float *yawCenter )
{
	float origin[3], angles[3];
	if( ParentFrame( origin, angles ))
	{
		vec3_t f, r, u;
		AngleVectors( angles, f, r, u );
		for( int i = 0; i < 3; ++i )
			out[i] = origin[i] + f[i] * g_Turret.pivot[0] - r[i] * g_Turret.pivot[1] + u[i] * g_Turret.pivot[2];
		*yawCenter = angles[1] + g_Turret.yawCenter;
		return;
	}
	VectorCopy( g_Turret.pivot, out );
	*yawCenter = g_Turret.yawCenter;
}

void Turret_Reset( void )
{
	memset( &g_Turret, 0, sizeof( g_Turret ));
}

// a new map: no blend left over
void Turret_LevelReset( void )
{
	Turret_Reset();
	g_flMountTime = g_flDismountTime = -100.0f;
}

int Turret_MsgFunc( const char *name, int size, void *buffer )
{
	if( !buffer || size != TURRET_MESSAGE_SIZE )
		return 1;
	BEGIN_READ( buffer, size );
	const int flags = READ_BYTE();
	g_Turret.heat = READ_BYTE() / 255.0f;
	g_Turret.spread = READ_BYTE() / 1000.0f;
	g_Turret.yawCenter = READ_SHORT() / 10.0f;
	g_Turret.yawRange = (float)READ_BYTE();
	g_Turret.pitchUp = (float)READ_CHAR();
	g_Turret.pitchDown = (float)READ_CHAR();
	for( int i = 0; i < 3; ++i )
		g_Turret.pivot[i] = READ_LONG() / 8.0f;
	g_Turret.parent = READ_SHORT();
	g_Turret.prop = READ_SHORT();
	const bool wasMounted = g_Turret.mounted;
	g_Turret.mounted = ( flags & TURRET_FLAG_MOUNTED ) != 0;
	g_Turret.overheated = ( flags & TURRET_FLAG_OVERHEATED ) != 0;
	const float now = gEngfuncs.GetClientTime();
	if( g_Turret.mounted && !wasMounted )
		g_flMountTime = now;
	if( !g_Turret.mounted )
	{
		if( wasMounted )
			g_flDismountTime = now;
		const float keepEye[3] = { g_vecLastEye[0], g_vecLastEye[1], g_vecLastEye[2] };
		Turret_Reset();
		g_vecLastEye[0] = keepEye[0]; g_vecLastEye[1] = keepEye[1]; g_vecLastEye[2] = keepEye[2];
	}
	return 1;
}

static float AngleDelta( float a, float b )
{
	float d = fmodf( a - b, 360.0f );
	if( d > 180.0f )
		d -= 360.0f;
	else if( d < -180.0f )
		d += 360.0f;
	return d;
}

void Turret_ClampViewAngles( float *angles )
{
	if( !g_Turret.mounted )
		return;
	if( g_Turret.yawRange > 0.0f )
	{
		float pivot[3], center;
		TurretPivot( pivot, &center );
		const float d = AngleDelta( angles[1], center );
		if( d > g_Turret.yawRange )
			angles[1] = center + g_Turret.yawRange;
		else if( d < -g_Turret.yawRange )
			angles[1] = center - g_Turret.yawRange;
	}
	if( angles[0] < -g_Turret.pitchUp )
		angles[0] = -g_Turret.pitchUp;
	if( angles[0] > g_Turret.pitchDown )
		angles[0] = g_Turret.pitchDown;
}

static float Smooth( float t )
{
	t = t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
	return t * t * ( 3.0f - 2.0f * t );
}

bool Turret_ViewOrigin( const float *viewangles, const float *normalEye, float *out )
{
	const float now = gEngfuncs.GetClientTime();
	if( g_Turret.mounted )
	{
		float pivot[3], center;
		TurretPivot( pivot, &center );
		vec3_t f, r, u;
		AngleVectors( viewangles, f, r, u );
		for( int i = 0; i < 3; ++i )
			g_vecLastEye[i] = pivot[i] - f[i] * TURRET_VIEW_FORWARD + u[i] * TURRET_VIEW_DOWN;
		// step in behind the gun
		const float k = Smooth(( now - g_flMountTime ) / TURRET_BLEND_TIME );
		for( int i = 0; i < 3; ++i )
			out[i] = normalEye[i] + ( g_vecLastEye[i] - normalEye[i] ) * k;
		return true;
	}
	// and back out after letting go
	const float k = 1.0f - Smooth(( now - g_flDismountTime ) / TURRET_BLEND_TIME );
	if( k <= 0.0f || now < g_flDismountTime )
		return false;
	for( int i = 0; i < 3; ++i )
		out[i] = normalEye[i] + ( g_vecLastEye[i] - normalEye[i] ) * k;
	return true;
}
