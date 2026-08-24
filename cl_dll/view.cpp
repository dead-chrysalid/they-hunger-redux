//========= Copyright (c) 1996-2002, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================

// view/refresh setup functions

#include "hud.h"
#include "cl_util.h"
#include "cvardef.h"
#include "usercmd.h"
#include "const.h"

#include "entity_state.h"
#include "cl_entity.h"
#include "ref_params.h"
#include "in_defs.h" // PITCH YAW ROLL
#include "pm_movevars.h"
#include "pm_shared.h"
#include "pm_defs.h"
#include "event_api.h"
#include "pmtrace.h"
#include "screenfade.h"
#include "shake.h"
#include "hltv.h"
#include "view.h"
#include "com_weapons.h"
#include "rt_live_editor.h"
float HUD_GetFOV( void );
extern int g_iPlayerMoveFlags;

// Spectator Mode
extern "C" 
{
	float vecNewViewAngles[3];
	int iHasNewViewAngles;
	float vecNewViewOrigin[3];
	int iHasNewViewOrigin;
	int iIsSpectator;
}

extern "C" 
{
	int CL_IsThirdPerson( void );
	void CL_CameraOffset( float *ofs );

	void DLLEXPORT V_CalcRefdef( struct ref_params_s *pparams );

	void PM_ParticleLine( float *start, float *end, int pcolor, float life, float vert );
	int PM_GetVisEntInfo( int ent );
	int PM_GetPhysEntInfo( int ent );
	void InterpolateAngles( float * start, float * end, float * output, float frac );
	void NormalizeAngles( float * angles );
	float Distance( const float * v1, const float * v2 );
	float AngleBetweenVectors(  const float * v1,  const float * v2 );

	float vJumpOrigin[3];
	float vJumpAngles[3];
}

void V_DropPunchAngle( float frametime, float *ev_punchangle );
void VectorAngles( const float *forward, float *angles );

#include "r_studioint.h"
#include "com_model.h"
#include "../game_shared/melee_fx_shared.h"
#include "../game_shared/weapon_recoil_shared.h"

extern engine_studio_api_t IEngineStudio;

/*
The view is allowed to move slightly from it's true position for bobbing,
but if it exceeds 8 pixels linear distance (spherical, not box), the list of
entities sent from the server may not include everything in the pvs, especially
when crossing a water boudnary.
*/

extern cvar_t	*cl_forwardspeed;
extern cvar_t	*chase_active;
extern cvar_t	*scr_ofsx, *scr_ofsy, *scr_ofsz;
extern cvar_t	*cl_vsmoothing;
extern cvar_t	*cl_viewbob;
extern Vector   dead_viewangles;

#define	CAM_MODE_RELAX		1
#define CAM_MODE_FOCUS		2
#define VIEWMODEL_SPRINT_TILT	-2.0f
#define VIEWMODEL_SPRINT_X	-3.0f
#define VIEWMODEL_SPRINT_Y	2.0f
#define VIEWMODEL_SPRINT_Z	-0.5f
#define VIEWMODEL_SPRINT_LERP	5.0f // Speed of transition between normal and sprint states
#define VIEWMODEL_SPRINT_BOB_SPEED_SCALE	1.6f
#define VIEWMODEL_SPRINT_BOB_STRENGTH_SCALE	1.5f
// ---------- Pistol ADS ----------
// Offsets are in view-space: X=forward, Y=right, Z=up.
// Each pistol has its own set so they can be tuned independently.
#define GLOCK_ADS_VIEWMODEL_X		-2.0f
#define GLOCK_ADS_VIEWMODEL_Y		-2.25f
#define GLOCK_ADS_VIEWMODEL_Z		2.55f
#define GLOCK_ADS_VIEWMODEL_PITCH	0.0f
#define GLOCK_ADS_VIEWMODEL_YAW		0.0f
#define GLOCK_ADS_VIEWMODEL_ROLL	0.0f

#define TAURUS_ADS_VIEWMODEL_X		-2.0f
#define TAURUS_ADS_VIEWMODEL_Y		-4.9f
#define TAURUS_ADS_VIEWMODEL_Z		2.9f
#define TAURUS_ADS_VIEWMODEL_PITCH	2.2f
#define TAURUS_ADS_VIEWMODEL_YAW	0.0f
#define TAURUS_ADS_VIEWMODEL_ROLL	0.0f

#define PYTHON_ADS_VIEWMODEL_X		-2.0f
#define PYTHON_ADS_VIEWMODEL_Y		-3.07f
#define PYTHON_ADS_VIEWMODEL_Z		2.0f
#define PYTHON_ADS_VIEWMODEL_PITCH	0.0f
#define PYTHON_ADS_VIEWMODEL_YAW	2.55f
#define PYTHON_ADS_VIEWMODEL_ROLL	4.0f

#define SHOTGUN_ADS_VIEWMODEL_X		3.0f
#define SHOTGUN_ADS_VIEWMODEL_Y		-4.5f
#define SHOTGUN_ADS_VIEWMODEL_Z		2.0f
#define SHOTGUN_ADS_VIEWMODEL_PITCH	0.0f
#define SHOTGUN_ADS_VIEWMODEL_YAW	0.0f
#define SHOTGUN_ADS_VIEWMODEL_ROLL	-6.0f

#define MP5_ADS_VIEWMODEL_X		2.0f
#define MP5_ADS_VIEWMODEL_Y		-4.71f
#define MP5_ADS_VIEWMODEL_Z		2.4f
#define MP5_ADS_VIEWMODEL_PITCH	0.0f
#define MP5_ADS_VIEWMODEL_YAW		0.0f
#define MP5_ADS_VIEWMODEL_ROLL		-3.0f

#define AP9_ADS_VIEWMODEL_X		-1.5f
#define AP9_ADS_VIEWMODEL_Y		-2.95f
#define AP9_ADS_VIEWMODEL_Z		2.75f
#define AP9_ADS_VIEWMODEL_PITCH	0.0f
#define AP9_ADS_VIEWMODEL_YAW		1.5f
#define AP9_ADS_VIEWMODEL_ROLL		0.0f

// Viewmodel slide easing rate while entering/exiting ADS.
// Higher values start faster and settle sooner (ease-out/log-like feel).
#define PISTOL_ADS_VIEWMODEL_EASE_RATE	8.0f

// ---------- Sniper / crossbow ADS ----------
// Same translational displacement as pistols; the viewmodel is additionally
// hidden around the transition mid-point to fake looking-through-scope.
#define SNIPER_ADS_VIEWMODEL_X		-3.0f
#define SNIPER_ADS_VIEWMODEL_Y		-4.75f
#define SNIPER_ADS_VIEWMODEL_Z		2.75f
#define SNIPER_ADS_VIEWMODEL_PITCH	0.0f
#define SNIPER_ADS_VIEWMODEL_YAW		0.0f
#define SNIPER_ADS_VIEWMODEL_ROLL	0.0f
#define SNIPER_ADS_VIEWMODEL_EASE_RATE	8.0f
// Blend value below which the viewmodel is hidden (0-1 range).
// At 0.5 the gun has slid halfway off-screen on the way in, so we
// blank it there and let it reappear at 0.5 on the way back out.
#define SNIPER_ADS_HIDE_THRESHOLD	0.5f

float g_flSniperAdsBlend = 0.0f;

vec3_t v_origin, v_angles, v_cl_angles, v_sim_org, v_lastAngles;
float v_frametime, v_lastDistance;	
float v_cameraRelaxAngle = 5.0f;
float v_cameraFocusAngle = 35.0f;
int v_cameraMode = CAM_MODE_FOCUS;
qboolean v_resetCamera = 1;

vec3_t v_client_aimangles;
vec3_t g_ev_punchangle;
static vec3_t g_ev_recoilpending;
static float g_flRecoilPendingTime = 0.0f;
static float g_flRecoilReturnRate = 4.0f;

cvar_t	*scr_ofsx;
cvar_t	*scr_ofsy;
cvar_t	*scr_ofsz;

cvar_t	*v_centermove;
cvar_t	*v_centerspeed;

cvar_t	*cl_bobcycle;
cvar_t	*cl_bob;
cvar_t	*cl_bobup;
cvar_t	*cl_waterdist;
cvar_t	*cl_chasedist;
cvar_t	*cl_viewmodel_sway;
cvar_t	*cl_viewmodel_sway_pos;
cvar_t	*cl_viewmodel_sway_ang;
cvar_t	*cl_viewmodel_sway_speed;
cvar_t	*cl_viewmodel_sway_limit;
cvar_t	*cl_viewmodel_sway_ads;
cvar_t	*cl_viewmodel_sway_move;
cvar_t	*cl_viewmodel_sway_move_speed;
cvar_t	*cl_viewmodel_sway_move_limit;
cvar_t	*cl_recoil_enabled;
cvar_t	*cl_recoil_scale;
cvar_t	*cl_recoil_attack_scale;
cvar_t	*cl_recoil_return_scale;
cvar_t	*cl_melee_fx_enabled;
cvar_t	*cl_melee_recoil_scale;
cvar_t	*cl_melee_shake_scale;
cvar_t	*cl_melee_umbrella_miss_recoil_pitch;
cvar_t	*cl_melee_umbrella_miss_recoil_pitch_rand;
cvar_t	*cl_melee_umbrella_miss_recoil_yaw_min;
cvar_t	*cl_melee_umbrella_miss_recoil_yaw_max;
cvar_t	*cl_melee_umbrella_miss_recoil_attack;
cvar_t	*cl_melee_umbrella_miss_recoil_return;
cvar_t	*cl_melee_umbrella_miss_recoil_max;
cvar_t	*cl_melee_shovel_recoil_pitch;
cvar_t	*cl_melee_shovel_recoil_pitch_rand;
cvar_t	*cl_melee_shovel_recoil_yaw_min;
cvar_t	*cl_melee_shovel_recoil_yaw_max;
cvar_t	*cl_melee_shovel_recoil_attack;
cvar_t	*cl_melee_shovel_recoil_return;
cvar_t	*cl_melee_shovel_recoil_max;
cvar_t	*cl_melee_umbrella_hit_shake_amp;
cvar_t	*cl_melee_umbrella_hit_shake_freq;
cvar_t	*cl_melee_umbrella_hit_shake_duration;
cvar_t	*cl_melee_shovel_secondary_shake_amp;
cvar_t	*cl_melee_shovel_secondary_shake_freq;
cvar_t	*cl_melee_shovel_secondary_shake_duration;

static float g_flMeleeShakeRemaining = 0.0f;
static float g_flMeleeShakeDuration = 0.0f;
static float g_flMeleeShakeAmplitude = 0.0f;
static float g_flMeleeShakeFrequency = 0.0f;
static float g_flMeleeShakePitchPhase = 0.0f;
static float g_flMeleeShakeYawPhase = 0.0f;
static float g_flMeleeShakeRollPhase = 0.0f;

#define WEAPON_RECOIL_CVAR_NAME_LENGTH 64
#define WEAPON_RECOIL_CVAR_VALUE_LENGTH 16
#define WEAPON_RECOIL_CVAR_COUNT 10

struct WeaponRecoilCvarSet
{
	int weaponId;
	char pitchName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char pitchRandomName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char yawMinName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char yawMaxName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char attackName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char returnName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char maxPitchName[WEAPON_RECOIL_CVAR_NAME_LENGTH];
	char pitchDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	char pitchRandomDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	char yawMinDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	char yawMaxDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	char attackDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	char returnDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	char maxPitchDefault[WEAPON_RECOIL_CVAR_VALUE_LENGTH];
	cvar_t *pitch;
	cvar_t *pitchRandom;
	cvar_t *yawMin;
	cvar_t *yawMax;
	cvar_t *attack;
	cvar_t *returnRate;
	cvar_t *maxPitch;
};

static WeaponRecoilCvarSet g_WeaponRecoilCvars[WEAPON_RECOIL_CVAR_COUNT];

// These cvars are not registered (so users can't cheat), so set the ->value field directly
// Register these cvars in V_Init() if needed for easy tweaking
cvar_t	v_iyaw_cycle		= {"v_iyaw_cycle", "2", 0, 2};
cvar_t	v_iroll_cycle		= {"v_iroll_cycle", "0.5", 0, 0.5};
cvar_t	v_ipitch_cycle		= {"v_ipitch_cycle", "1", 0, 1};
cvar_t	v_iyaw_level		= {"v_iyaw_level", "0.3", 0, 0.3};
cvar_t	v_iroll_level		= {"v_iroll_level", "0.1", 0, 0.1};
cvar_t	v_ipitch_level		= {"v_ipitch_level", "0.3", 0, 0.3};

float	v_idlescale;  // used by TFC for concussion grenade effect

//=============================================================================
/*
void V_NormalizeAngles( float *angles )
{
	int i;

	// Normalize angles
	for( i = 0; i < 3; i++ )
	{
		if( angles[i] > 180.0f )
		{
			angles[i] -= 360.0f;
		}
		else if( angles[i] < -180.0f )
		{
			angles[i] += 360.0f;
		}
	}
}

===================
V_InterpolateAngles

Interpolate Euler angles.
FIXME:  Use Quaternions to avoid discontinuities
Frac is 0.0 to 1.0 ( i.e., should probably be clamped, but doesn't have to be )
===================

void V_InterpolateAngles( float *start, float *end, float *output, float frac )
{
	int i;
	float ang1, ang2;
	float d;

	V_NormalizeAngles( start );
	V_NormalizeAngles( end );

	for( i = 0 ; i < 3 ; i++ )
	{
		ang1 = start[i];
		ang2 = end[i];

		d = ang2 - ang1;
		if( d > 180.0f )
		{
			d -= 360.0f;
		}
		else if( d < -180.0f )
		{
			d += 360.0f;
		}

		output[i] = ang1 + d * frac;
	}

	V_NormalizeAngles( output );
} */

// Quakeworld bob code, this fixes jitters in the mutliplayer since the clock (pparams->time) isn't quite linear
float V_CalcBob( struct ref_params_s *pparams )
{
	static double bobtime;
	static float bob;
	float cycle;
	static float lasttime;
	vec3_t	vel;
	float flBobSpeedScale = 1.0f;
	float flBobStrengthScale = 1.0f;

	if( pparams->onground == -1 ||
		 pparams->time == lasttime )
	{
		// just use old value
		return bob;	
	}

	lasttime = pparams->time;

	// Sprinting increases both bob tempo and bob intensity.
	if( !( g_iPlayerMoveFlags & PM_PLAYER_SPRINT_DISABLED ) &&
		pparams->cmd && ( pparams->cmd->buttons & IN_RUN ) &&
		( pparams->cmd->buttons & IN_FORWARD ) && pparams->cmd->forwardmove > 0.0f &&
		pparams->onground != -1 && pparams->waterlevel == 0 )
	{
		const float flXYSpeed = sqrt( pparams->simvel[0] * pparams->simvel[0] + pparams->simvel[1] * pparams->simvel[1] );
		if( flXYSpeed > 120.0f )
		{
			flBobSpeedScale = VIEWMODEL_SPRINT_BOB_SPEED_SCALE;
			flBobStrengthScale = VIEWMODEL_SPRINT_BOB_STRENGTH_SCALE;
		}
	}

	bobtime += pparams->frametime * flBobSpeedScale;
	cycle = bobtime - (int)( bobtime / cl_bobcycle->value ) * cl_bobcycle->value;
	cycle /= cl_bobcycle->value;

	if( cycle < cl_bobup->value )
	{
		cycle = M_PI_F * cycle / cl_bobup->value;
	}
	else
	{
		cycle = M_PI_F + M_PI_F * ( cycle - cl_bobup->value )/( 1.0f - cl_bobup->value );
	}

	// bob is proportional to simulated velocity in the xy plane
	// (don't count Z, or jumping messes it up)
	VectorCopy( pparams->simvel, vel );
	vel[2] = 0;

	bob = sqrt( vel[0] * vel[0] + vel[1] * vel[1] ) * cl_bob->value * flBobStrengthScale;
	bob = bob * 0.3f + bob * 0.7f * sin(cycle);
	bob = Q_min( bob, 4.0f );
	bob = Q_max( bob, -7.0f );
	return bob;
}

/*
===============
V_CalcRoll
Used by view and sv_user
===============
*/
float V_CalcRoll( vec3_t angles, vec3_t velocity, float rollangle, float rollspeed )
{
	float sign;
	float side;
	float value;
	vec3_t forward, right, up;

	AngleVectors( angles, forward, right, up );

	side = DotProduct( velocity, right );
	sign = side < 0.0f ? -1.0f : 1.0f;
	side = fabs( side );

	value = rollangle;
	if( side < rollspeed )
	{
		side = side * value / rollspeed;
	}
	else
	{
		side = value;
	}
	return side * sign;
}

typedef struct pitchdrift_s
{
	float pitchvel;
	int nodrift;
	float driftmove;
	double laststop;
} pitchdrift_t;

static pitchdrift_t pd;

/*
===============
V_DriftPitch

Moves the client pitch angle towards idealpitch sent by the server.

If the user is adjusting pitch manually, either with lookup/lookdown,
mlook and mouse, or klook and keyboard, pitch drifting is constantly stopped.
===============
*/

/* 
============================================================================== 
						VIEW RENDERING 
============================================================================== 
*/ 

/*
==================
V_CalcGunAngle
==================
*/
void V_CalcGunAngle( struct ref_params_s *pparams )
{	
	cl_entity_t *viewent;

	viewent = gEngfuncs.GetViewModel();
	if( !viewent )
		return;

	viewent->angles[YAW] = pparams->viewangles[YAW] + pparams->crosshairangle[YAW];
	viewent->angles[PITCH] = -pparams->viewangles[PITCH] + pparams->crosshairangle[PITCH] * 0.25f;
	viewent->angles[ROLL] -= v_idlescale * sin( pparams->time * v_iroll_cycle.value ) * v_iroll_level.value;

	// don't apply all of the v_ipitch to prevent normally unseen parts of viewmodel from coming into view.
	viewent->angles[PITCH] -= v_idlescale * sin( pparams->time * v_ipitch_cycle.value ) * ( v_ipitch_level.value * 0.5f );
	viewent->angles[YAW] -= v_idlescale * sin( pparams->time * v_iyaw_cycle.value ) * v_iyaw_level.value;

	if( !( cl_viewbob && cl_viewbob->value ))
	{
		VectorCopy( viewent->angles, viewent->curstate.angles );
		VectorCopy( viewent->angles, viewent->latched.prevangles );
	}
}

static float V_ClampFloat( float value, float minValue, float maxValue )
{
	if( value < minValue )
		return minValue;
	if( value > maxValue )
		return maxValue;
	return value;
}

static float V_MaxFloat( float a, float b )
{
	return ( a > b ) ? a : b;
}

static float V_GetCvarFloatDefault( const cvar_t *pCvar, float flDefault )
{
	return pCvar ? pCvar->value : flDefault;
}

static float V_GetPositiveCvarFloat( const cvar_t *pCvar, float flDefault )
{
	return V_MaxFloat( V_GetCvarFloatDefault( pCvar, flDefault ), 0.0f );
}

static float V_GetCvarFloatDefaultByName( const char *pszName, float flDefault )
{
	// Recoil cvars are shared with the server DLL. That DLL may be unloaded
	// between leaving a game and loading a save, so never retain its cvar
	// addresses across frames.
	return V_GetCvarFloatDefault( gEngfuncs.pfnGetCvarPointer( pszName ), flDefault );
}

static float V_GetPositiveCvarFloatByName( const char *pszName, float flDefault )
{
	return V_MaxFloat( V_GetCvarFloatDefaultByName( pszName, flDefault ), 0.0f );
}

static void V_RegisterWeaponRecoilCvar( cvar_t **ppCvar, char *pszName, int iNameSize, char *pszDefault, int iDefaultSize,
	const char *pszWeaponName, const char *pszValueName, float flDefaultValue )
{
	safe_snprintf( pszName, iNameSize, "cl_recoil_%s_%s", pszWeaponName, pszValueName );
	safe_snprintf( pszDefault, iDefaultSize, "%.4g", flDefaultValue );
	*ppCvar = gEngfuncs.pfnRegisterVariable( pszName, pszDefault, FCVAR_ARCHIVE );
}

static void V_RegisterWeaponRecoilCvarsForSlot( WeaponRecoilCvarSet *pSlot, int iWeaponId )
{
	const char *pszWeaponName = WeaponRecoilGetShortName( iWeaponId );
	const WeaponRecoilTuning tuning = WeaponRecoilGetTuning( iWeaponId );

	pSlot->weaponId = iWeaponId;

	V_RegisterWeaponRecoilCvar( &pSlot->pitch, pSlot->pitchName, sizeof( pSlot->pitchName ), pSlot->pitchDefault, sizeof( pSlot->pitchDefault ),
		pszWeaponName, "pitch", tuning.pitch );
	V_RegisterWeaponRecoilCvar( &pSlot->pitchRandom, pSlot->pitchRandomName, sizeof( pSlot->pitchRandomName ), pSlot->pitchRandomDefault, sizeof( pSlot->pitchRandomDefault ),
		pszWeaponName, "pitch_rand", tuning.pitchRandom );
	V_RegisterWeaponRecoilCvar( &pSlot->yawMin, pSlot->yawMinName, sizeof( pSlot->yawMinName ), pSlot->yawMinDefault, sizeof( pSlot->yawMinDefault ),
		pszWeaponName, "yaw_min", tuning.yawMin );
	V_RegisterWeaponRecoilCvar( &pSlot->yawMax, pSlot->yawMaxName, sizeof( pSlot->yawMaxName ), pSlot->yawMaxDefault, sizeof( pSlot->yawMaxDefault ),
		pszWeaponName, "yaw_max", tuning.yawMax );
	V_RegisterWeaponRecoilCvar( &pSlot->attack, pSlot->attackName, sizeof( pSlot->attackName ), pSlot->attackDefault, sizeof( pSlot->attackDefault ),
		pszWeaponName, "attack", tuning.attackTime );
	V_RegisterWeaponRecoilCvar( &pSlot->returnRate, pSlot->returnName, sizeof( pSlot->returnName ), pSlot->returnDefault, sizeof( pSlot->returnDefault ),
		pszWeaponName, "return", tuning.returnRate );
	V_RegisterWeaponRecoilCvar( &pSlot->maxPitch, pSlot->maxPitchName, sizeof( pSlot->maxPitchName ), pSlot->maxPitchDefault, sizeof( pSlot->maxPitchDefault ),
		pszWeaponName, "max", tuning.maxPitch );
}

static void V_RegisterWeaponRecoilCvars( void )
{
	static const int weaponIds[WEAPON_RECOIL_CVAR_COUNT] =
	{
		WEAPON_GLOCK,
		WEAPON_PYTHON,
		WEAPON_MP5,
		WEAPON_SHOTGUN,
		WEAPON_GAUSS,
		WEAPON_AP9,
		WEAPON_SNIPER,
		WEAPON_TFCSNIPER,
		WEAPON_TAURUS,
		WEAPON_CHAINGUN
	};

	for( int i = 0; i < WEAPON_RECOIL_CVAR_COUNT; ++i )
		V_RegisterWeaponRecoilCvarsForSlot( &g_WeaponRecoilCvars[i], weaponIds[i] );
}

static WeaponRecoilCvarSet *V_FindWeaponRecoilCvars( int iWeaponId )
{
	for( int i = 0; i < WEAPON_RECOIL_CVAR_COUNT; ++i )
	{
		if( g_WeaponRecoilCvars[i].weaponId == iWeaponId )
			return &g_WeaponRecoilCvars[i];
	}

	return NULL;
}

static WeaponRecoilTuning V_GetWeaponRecoilTuningFromCvars( int iWeaponId )
{
	WeaponRecoilTuning tuning = WeaponRecoilGetTuning( iWeaponId );
	WeaponRecoilCvarSet *pCvars = V_FindWeaponRecoilCvars( iWeaponId );

	if( !pCvars )
		return tuning;

	tuning.pitch = V_GetPositiveCvarFloatByName( pCvars->pitchName, tuning.pitch );
	tuning.pitchRandom = V_GetPositiveCvarFloatByName( pCvars->pitchRandomName, tuning.pitchRandom );
	tuning.yawMin = V_GetCvarFloatDefaultByName( pCvars->yawMinName, tuning.yawMin );
	tuning.yawMax = V_GetCvarFloatDefaultByName( pCvars->yawMaxName, tuning.yawMax );
	tuning.attackTime = V_GetPositiveCvarFloatByName( pCvars->attackName, tuning.attackTime );
	tuning.returnRate = V_GetPositiveCvarFloatByName( pCvars->returnName, tuning.returnRate );
	tuning.maxPitch = V_GetPositiveCvarFloatByName( pCvars->maxPitchName, tuning.maxPitch );

	if( tuning.yawMin > tuning.yawMax )
	{
		const float flYawMin = tuning.yawMin;
		tuning.yawMin = tuning.yawMax;
		tuning.yawMax = flYawMin;
	}

	return tuning;
}

static float V_RandomFloatRange( float flMin, float flMax, unsigned int iRandomSeed, unsigned int iSeedOffset )
{
	if( flMin >= flMax )
		return flMin;

	return UTIL_SharedRandomFloat( iRandomSeed + iSeedOffset, flMin, flMax );
}

static void V_ClampQueuedWeaponRecoilPitch( float flMaxPitch )
{
	if( flMaxPitch <= 0.0f )
		return;

	const float flTargetPitch = g_ev_punchangle[0] + g_ev_recoilpending[0];

	if( flTargetPitch < -flMaxPitch )
	{
		const float flAllowedPending = -flMaxPitch - g_ev_punchangle[0];
		g_ev_recoilpending[0] = ( flAllowedPending > 0.0f ) ? 0.0f : flAllowedPending;
	}
	else if( flTargetPitch > flMaxPitch )
	{
		const float flAllowedPending = flMaxPitch - g_ev_punchangle[0];
		g_ev_recoilpending[0] = ( flAllowedPending < 0.0f ) ? 0.0f : flAllowedPending;
	}
}

static void V_ApplyQueuedWeaponRecoil( float frametime )
{
	if( frametime <= 0.0f || g_flRecoilPendingTime <= 0.0f )
		return;

	const float flBlend = V_ClampFloat( frametime / g_flRecoilPendingTime, 0.0f, 1.0f );

	for( int i = 0; i < 3; ++i )
	{
		const float flDelta = g_ev_recoilpending[i] * flBlend;
		g_ev_punchangle[i] += flDelta;
		g_ev_recoilpending[i] -= flDelta;
	}

	g_flRecoilPendingTime -= frametime;

	const float flPendingLengthSq =
		g_ev_recoilpending[0] * g_ev_recoilpending[0] +
		g_ev_recoilpending[1] * g_ev_recoilpending[1] +
		g_ev_recoilpending[2] * g_ev_recoilpending[2];

	if( g_flRecoilPendingTime <= 0.0f || flPendingLengthSq < 0.000001f )
	{
		VectorClear( g_ev_recoilpending );
		g_flRecoilPendingTime = 0.0f;
	}
}

void V_ApplyWeaponRecoilKick( int iWeaponId, float flEventScale, unsigned int iRandomSeed )
{
	if( V_GetCvarFloatDefaultByName( "cl_recoil_enabled", 1.0f ) <= 0.0f )
		return;

	WeaponRecoilTuning tuning = V_GetWeaponRecoilTuningFromCvars( iWeaponId );
	if( !( tuning.flags & WEAPON_RECOIL_ENABLED ) )
		return;

	const float flGlobalScale = V_GetPositiveCvarFloatByName( "cl_recoil_scale", 1.0f );
	if( flGlobalScale <= 0.0f || flEventScale <= 0.0f )
		return;

	const float flScaledKick = flGlobalScale * flEventScale;
	const float flPitch = ( tuning.pitch + V_RandomFloatRange( 0.0f, tuning.pitchRandom, iRandomSeed, 17 ) ) * flScaledKick;
	const float flYaw = V_RandomFloatRange( tuning.yawMin, tuning.yawMax, iRandomSeed, 29 ) * flScaledKick;
	const float flAttackScale = V_GetPositiveCvarFloatByName( "cl_recoil_attack_scale", 1.0f );
	const float flAttackTime = tuning.attackTime * flAttackScale;

	g_ev_recoilpending[0] -= flPitch;
	g_ev_recoilpending[1] += flYaw;
	g_flRecoilPendingTime = V_MaxFloat( g_flRecoilPendingTime, flAttackTime );
	g_flRecoilReturnRate = tuning.returnRate;

	V_ClampQueuedWeaponRecoilPitch( tuning.maxPitch );

	if( flAttackTime <= 0.0f )
	{
		VectorAdd( g_ev_punchangle, g_ev_recoilpending, g_ev_punchangle );
		VectorClear( g_ev_recoilpending );
		g_flRecoilPendingTime = 0.0f;
	}
}

static void V_ApplyMeleeQueuedRecoil( cvar_t *pPitch, cvar_t *pPitchRandom, cvar_t *pYawMin, cvar_t *pYawMax,
	cvar_t *pAttack, cvar_t *pReturn, cvar_t *pMax, float flDefaultPitch, float flDefaultPitchRandom,
	float flDefaultYawMin, float flDefaultYawMax, float flDefaultAttack, float flDefaultReturn,
	float flDefaultMax, unsigned int iRandomSeed )
{
	const float flGlobalScale = V_GetPositiveCvarFloat( cl_melee_recoil_scale, 1.0f );
	if( flGlobalScale <= 0.0f )
		return;

	const float flPitch = ( V_GetPositiveCvarFloat( pPitch, flDefaultPitch ) +
		V_RandomFloatRange( 0.0f, V_GetPositiveCvarFloat( pPitchRandom, flDefaultPitchRandom ), iRandomSeed, 43 ) ) * flGlobalScale;
	float flYawMin = V_GetCvarFloatDefault( pYawMin, flDefaultYawMin );
	float flYawMax = V_GetCvarFloatDefault( pYawMax, flDefaultYawMax );

	if( flYawMin > flYawMax )
	{
		const float flSwap = flYawMin;
		flYawMin = flYawMax;
		flYawMax = flSwap;
	}

	const float flYaw = V_RandomFloatRange( flYawMin, flYawMax, iRandomSeed, 47 ) * flGlobalScale;
	const float flAttackTime = V_GetPositiveCvarFloat( pAttack, flDefaultAttack );
	const float flMaxPitch = V_GetPositiveCvarFloat( pMax, flDefaultMax );

	g_ev_recoilpending[0] += flPitch;
	g_ev_recoilpending[1] += flYaw;
	g_flRecoilPendingTime = V_MaxFloat( g_flRecoilPendingTime, flAttackTime );
	g_flRecoilReturnRate = V_GetPositiveCvarFloat( pReturn, flDefaultReturn );

	V_ClampQueuedWeaponRecoilPitch( flMaxPitch );

	if( flAttackTime <= 0.0f )
	{
		VectorAdd( g_ev_punchangle, g_ev_recoilpending, g_ev_punchangle );
		VectorClear( g_ev_recoilpending );
		g_flRecoilPendingTime = 0.0f;
	}
}

static void V_StartMeleeViewShake( cvar_t *pAmplitude, cvar_t *pFrequency, cvar_t *pDuration,
	float flDefaultAmplitude, float flDefaultFrequency, float flDefaultDuration, unsigned int iRandomSeed )
{
	const float flShakeScale = V_GetPositiveCvarFloat( cl_melee_shake_scale, 1.0f );
	const float flAmplitude = V_GetPositiveCvarFloat( pAmplitude, flDefaultAmplitude ) * flShakeScale;
	const float flDuration = V_GetPositiveCvarFloat( pDuration, flDefaultDuration );

	if( flAmplitude <= 0.0f || flDuration <= 0.0f )
		return;

	g_flMeleeShakeAmplitude = flAmplitude;
	g_flMeleeShakeFrequency = V_GetPositiveCvarFloat( pFrequency, flDefaultFrequency );
	g_flMeleeShakeDuration = flDuration;
	g_flMeleeShakeRemaining = flDuration;
	g_flMeleeShakePitchPhase = V_RandomFloatRange( 0.0f, 6.2831853f, iRandomSeed, 53 );
	g_flMeleeShakeYawPhase = V_RandomFloatRange( 0.0f, 6.2831853f, iRandomSeed, 59 );
	g_flMeleeShakeRollPhase = V_RandomFloatRange( 0.0f, 6.2831853f, iRandomSeed, 61 );
}

void V_ApplyMeleeFeedback( int iEffect, unsigned int iRandomSeed )
{
	if( cl_melee_fx_enabled && cl_melee_fx_enabled->value <= 0.0f )
		return;

	switch( iEffect )
	{
	case MELEE_FEEDBACK_UMBRELLA_MISS:
		V_ApplyMeleeQueuedRecoil(
			cl_melee_umbrella_miss_recoil_pitch,
			cl_melee_umbrella_miss_recoil_pitch_rand,
			cl_melee_umbrella_miss_recoil_yaw_min,
			cl_melee_umbrella_miss_recoil_yaw_max,
			cl_melee_umbrella_miss_recoil_attack,
			cl_melee_umbrella_miss_recoil_return,
			cl_melee_umbrella_miss_recoil_max,
			1.0f, 0.15f, -0.12f, 0.12f, 0.055f, 8.0f, 2.4f, iRandomSeed );
		break;
	case MELEE_FEEDBACK_UMBRELLA_HIT:
		V_StartMeleeViewShake(
			cl_melee_umbrella_hit_shake_amp,
			cl_melee_umbrella_hit_shake_freq,
			cl_melee_umbrella_hit_shake_duration,
			0.35f, 48.0f, 0.12f, iRandomSeed );
		break;
	case MELEE_FEEDBACK_SHOVEL_PRIMARY:
		V_ApplyMeleeQueuedRecoil(
			cl_melee_shovel_recoil_pitch,
			cl_melee_shovel_recoil_pitch_rand,
			cl_melee_shovel_recoil_yaw_min,
			cl_melee_shovel_recoil_yaw_max,
			cl_melee_shovel_recoil_attack,
			cl_melee_shovel_recoil_return,
			cl_melee_shovel_recoil_max,
			1.65f, 0.25f, -0.18f, 0.18f, 0.07f, 7.5f, 3.2f, iRandomSeed );
		break;
	case MELEE_FEEDBACK_SHOVEL_SECONDARY:
		V_StartMeleeViewShake(
			cl_melee_shovel_secondary_shake_amp,
			cl_melee_shovel_secondary_shake_freq,
			cl_melee_shovel_secondary_shake_duration,
			0.4f, 44.0f, 0.12f, iRandomSeed );
		break;
	default:
		break;
	}
}

static void V_ApplyMeleeViewShake( float frametime, float *viewangles )
{
	if( g_flMeleeShakeRemaining <= 0.0f || g_flMeleeShakeDuration <= 0.0f || g_flMeleeShakeAmplitude <= 0.0f )
		return;

	const float flElapsed = g_flMeleeShakeDuration - g_flMeleeShakeRemaining;
	const float flFade = V_ClampFloat( g_flMeleeShakeRemaining / g_flMeleeShakeDuration, 0.0f, 1.0f );
	const float flCycle = flElapsed * g_flMeleeShakeFrequency * 6.2831853f;
	const float flAmplitude = g_flMeleeShakeAmplitude * flFade;

	viewangles[PITCH] += sinf( flCycle + g_flMeleeShakePitchPhase ) * flAmplitude;
	viewangles[YAW] += sinf( flCycle * 0.73f + g_flMeleeShakeYawPhase ) * flAmplitude * 0.55f;
	viewangles[ROLL] += sinf( flCycle * 1.21f + g_flMeleeShakeRollPhase ) * flAmplitude * 0.25f;

	g_flMeleeShakeRemaining -= frametime;
	if( g_flMeleeShakeRemaining <= 0.0f )
	{
		g_flMeleeShakeRemaining = 0.0f;
		g_flMeleeShakeDuration = 0.0f;
	}
}

static float V_DotProduct( const float *a, const float *b )
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static float V_VectorLength( const float *v )
{
	return sqrtf( V_DotProduct( v, v ) );
}

static void V_NormalizeVector( float *v )
{
	const float length = V_VectorLength( v );
	if( length <= 0.0001f )
		return;

	const float invLength = 1.0f / length;
	v[0] *= invLength;
	v[1] *= invLength;
	v[2] *= invLength;
}

static float V_GetViewModelSwayScale( const cl_entity_t *view )
{
	const char *pViewmodelName = ( view && view->model && view->model->name ) ? view->model->name : "";

	if( !stricmp( pViewmodelName, "models/v_9mmhandgun.mdl" ) )
		return 0.8f;
	if( !stricmp( pViewmodelName, "models/v_taurus.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_357.mdl" ) )
		return 0.8f;
	if( !stricmp( pViewmodelName, "models/v_ap9.mdl" ) )
		return 0.7f;
	if( !stricmp( pViewmodelName, "models/v_9mmar.mdl" ) )
		return 1.0f;
	if( !stricmp( pViewmodelName, "models/v_shotgun.mdl" ) )
		return 1.8f;
	if( !stricmp( pViewmodelName, "models/v_hkg36.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_mosin.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_crossbow.mdl" ) )
		return 1.25f;
	if( !stricmp( pViewmodelName, "models/v_umbrella.mdl" ) )
		return 0.6f;
	if( !stricmp( pViewmodelName, "models/v_shovel.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_chainsaw.mdl" ) )
		return 1.0f;
	if( !stricmp( pViewmodelName, "models/v_grenade.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_satchel.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_satchel_radio.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_squeak.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_tripmine.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_tnt.mdl" ) )
		return 1.0f;
	if( !stricmp( pViewmodelName, "models/v_rpg.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_gauss.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_hgun.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_tfc_sniper.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_tfac.mdl" ) ||
		!stricmp( pViewmodelName, "models/v_syringe.mdl" ) )
		return 1.0f;

	return 1.0f;
}

static void V_AddViewModelSway( struct ref_params_s *pparams, cl_entity_t *view, float adsBlend )
{
	static vec3_t lastFacing;
	static vec3_t lagOrigin;
	static vec3_t swayOffset;
	static vec3_t moveOffset;
	static vec3_t swayAng;
	static qboolean initialized = false;
	vec3_t viewAngles, forward, right, up;

	if( !view || !cl_viewmodel_sway || cl_viewmodel_sway->value <= 0.0f )
	{
		initialized = false;
		VectorClear( lastFacing );
		VectorClear( lagOrigin );
		VectorClear( swayOffset );
		VectorClear( moveOffset );
		VectorClear( swayAng );
		return;
	}

	VectorCopy( pparams->cl_viewangles, viewAngles );
	AngleVectors( viewAngles, forward, right, up );

	if( !initialized || pparams->frametime <= 0.0f )
	{
		VectorCopy( forward, lastFacing );
		VectorCopy( pparams->simorg, lagOrigin );
		VectorClear( swayOffset );
		VectorClear( moveOffset );
		VectorClear( swayAng );
		initialized = true;
		return;
	}

	const float flDt = V_ClampFloat( pparams->frametime, 0.0f, 0.1f );
	const float flPosScale = cl_viewmodel_sway_pos ? cl_viewmodel_sway_pos->value : 6.0f;
	const float flAngScale = cl_viewmodel_sway_ang ? cl_viewmodel_sway_ang->value : 0.0f;
	const float flLimit = cl_viewmodel_sway_limit ? cl_viewmodel_sway_limit->value : 1.5f;
	const float flSpeed = cl_viewmodel_sway_speed ? cl_viewmodel_sway_speed->value : 5.0f;
	const float flAdsScale = cl_viewmodel_sway_ads ? cl_viewmodel_sway_ads->value : 0.35f;
	const float flScale = V_GetViewModelSwayScale( view ) * ( 1.0f - ( V_ClampFloat( adsBlend, 0.0f, 1.0f ) * ( 1.0f - flAdsScale ) ) );
	float flCatchupSpeed = flSpeed;
	vec3_t difference, originDifference, targetOffset, targetMoveOffset, targetAng;

	for( int i = 0; i < 3; ++i )
		difference[i] = forward[i] - lastFacing[i];

	const float flDiff = V_VectorLength( difference );
	if( flDiff > flLimit && flLimit > 0.0f )
		flCatchupSpeed *= flDiff / flLimit;

	const float flLagAlpha = 1.0f - expf( -flCatchupSpeed * flDt );
	const float flVisualAlpha = 1.0f - expf( -( flSpeed * 0.75f ) * flDt );
	const float flRightLag = V_DotProduct( difference, right );
	const float flUpLag = V_DotProduct( difference, up );
	const float flForwardLag = V_DotProduct( difference, forward );

	for( int i = 0; i < 3; ++i )
	{
		targetOffset[i] = right[i] * ( -flRightLag * flPosScale * flScale );
		targetOffset[i] += up[i] * ( -flUpLag * flPosScale * 0.25f * flScale );
		targetOffset[i] += forward[i] * ( -flForwardLag * flPosScale * 0.15f * flScale );
	}

	targetAng[PITCH] = flUpLag * flAngScale * flScale;
	targetAng[YAW] = -flRightLag * flAngScale * flScale;
	targetAng[ROLL] = -flRightLag * flAngScale * 0.5f * flScale;

	for( int i = 0; i < 3; ++i )
	{
		swayOffset[i] += ( targetOffset[i] - swayOffset[i] ) * flVisualAlpha;
		swayAng[i] += ( targetAng[i] - swayAng[i] ) * flVisualAlpha;
	}

	for( int i = 0; i < 3; ++i )
		originDifference[i] = lagOrigin[i] - pparams->simorg[i];

	const float flOriginDiff = V_VectorLength( originDifference );
	if( flOriginDiff > 128.0f )
	{
		VectorCopy( pparams->simorg, lagOrigin );
		VectorClear( moveOffset );
		VectorClear( originDifference );
	}

	const float flMoveScale = cl_viewmodel_sway_move ? cl_viewmodel_sway_move->value : 0.12f;
	const float flMoveSpeed = cl_viewmodel_sway_move_speed ? cl_viewmodel_sway_move_speed->value : 10.0f;
	const float flMoveLimit = cl_viewmodel_sway_move_limit ? cl_viewmodel_sway_move_limit->value : 18.0f;
	const float flMoveAlpha = 1.0f - expf( -flMoveSpeed * flDt );
	float flForwardMove = V_DotProduct( originDifference, forward );
	float flRightMove = V_DotProduct( originDifference, right );
	float flUpMove = V_DotProduct( originDifference, up );

	flForwardMove = V_ClampFloat( flForwardMove, -flMoveLimit, flMoveLimit );
	flRightMove = V_ClampFloat( flRightMove, -flMoveLimit, flMoveLimit );
	flUpMove = V_ClampFloat( flUpMove, -flMoveLimit, flMoveLimit );

	for( int i = 0; i < 3; ++i )
	{
		targetMoveOffset[i] = forward[i] * ( flForwardMove * flMoveScale * flScale );
		targetMoveOffset[i] += right[i] * ( flRightMove * flMoveScale * flScale );
		targetMoveOffset[i] += up[i] * ( flUpMove * flMoveScale * 0.35f * flScale );
		moveOffset[i] += ( targetMoveOffset[i] - moveOffset[i] ) * flMoveAlpha;
	}

	for( int i = 0; i < 3; ++i )
	{
		view->origin[i] += swayOffset[i];
		view->origin[i] += moveOffset[i];
	}

	view->angles[PITCH] += swayAng[PITCH];
	view->angles[YAW] += swayAng[YAW];
	view->angles[ROLL] += swayAng[ROLL];

	for( int i = 0; i < 3; ++i )
		lastFacing[i] += difference[i] * flLagAlpha;

	V_NormalizeVector( lastFacing );

	for( int i = 0; i < 3; ++i )
		lagOrigin[i] += ( pparams->simorg[i] - lagOrigin[i] ) * flMoveAlpha;
}

/*
==============
V_AddIdle

Idle swaying
==============
*/
void V_AddIdle( struct ref_params_s *pparams )
{
	pparams->viewangles[ROLL] += v_idlescale * sin( pparams->time * v_iroll_cycle.value ) * v_iroll_level.value;
	pparams->viewangles[PITCH] += v_idlescale * sin( pparams->time * v_ipitch_cycle.value ) * v_ipitch_level.value;
	pparams->viewangles[YAW] += v_idlescale * sin( pparams->time * v_iyaw_cycle.value ) * v_iyaw_level.value;
}

/*
==============
V_CalcViewRoll

Roll is induced by movement and damage
==============
*/
void V_CalcViewRoll( struct ref_params_s *pparams )
{
	float side;
	cl_entity_t *viewentity;

	viewentity = gEngfuncs.GetEntityByIndex( pparams->viewentity );
	if( !viewentity )
		return;

	side = V_CalcRoll( viewentity->angles, pparams->simvel, pparams->movevars->rollangle, pparams->movevars->rollspeed );

	pparams->viewangles[ROLL] += side;

	if( pparams->health <= 0 && ( pparams->viewheight[2] != 0 ) )
	{
		// only roll the view if the player is dead and the viewheight[2] is nonzero 
		// this is so deadcam in multiplayer will work.
		pparams->viewangles[ROLL] = 80;	// dead view angle
		return;
	}
}

/*
==================
V_CalcIntermissionRefdef

==================
*/
void V_CalcIntermissionRefdef( struct ref_params_s *pparams )
{
	cl_entity_t /**ent,*/ *view;
	float old;

	// ent is the player model ( visible when out of body )
	//ent = gEngfuncs.GetLocalPlayer();

	// view is the weapon model (only visible from inside body )
	view = gEngfuncs.GetViewModel();

	VectorCopy( pparams->simorg, pparams->vieworg );
	VectorCopy( pparams->cl_viewangles, pparams->viewangles );

	view->model = NULL;

	// allways idle in intermission
	old = v_idlescale;
	v_idlescale = 1;

	V_AddIdle( pparams );

	if( gEngfuncs.IsSpectateOnly() )
	{
		// in HLTV we must go to 'intermission' position by ourself
		VectorCopy( gHUD.m_Spectator.m_cameraOrigin, pparams->vieworg );
		VectorCopy( gHUD.m_Spectator.m_cameraAngles, pparams->viewangles );
	}

	v_idlescale = old;

	v_cl_angles = pparams->cl_viewangles;
	v_origin = pparams->vieworg;
	v_angles = pparams->viewangles;
}

#define ORIGIN_BACKUP 64
#define ORIGIN_MASK ( ORIGIN_BACKUP - 1 )

typedef struct 
{
	float Origins[ORIGIN_BACKUP][3];
	float OriginTime[ORIGIN_BACKUP];

	float Angles[ORIGIN_BACKUP][3];
	float AngleTime[ORIGIN_BACKUP];

	int CurrentOrigin;
	int CurrentAngle;
} viewinterp_t;

/*
==================
V_CalcRefdef

==================
*/
void V_CalcNormalRefdef( struct ref_params_s *pparams )
{
	cl_entity_t *ent, *view;
	int i;
	vec3_t angles;
	float bob, waterOffset;
	qboolean sprinting;
	static float sprintProgress = 0.0f;  // 0.0 to 1.0 animation state
	static qboolean sprintSoundActive = false;
	static float pistolAdsBlend = 0.0f;  // shared blend for Glock / Taurus / Python
	// sniperAdsBlend is now global: g_flSniperAdsBlend
	static viewinterp_t ViewInterp;

	static float oldz = 0;
	static float lasttime;

	vec3_t camAngles, camForward, camRight, camUp;
	cl_entity_t *pwater;

	if( gEngfuncs.IsSpectateOnly() )
	{
		ent = gEngfuncs.GetEntityByIndex( g_iUser2 );
	}
	else
	{
		// ent is the player model ( visible when out of body )
		ent = gEngfuncs.GetLocalPlayer();
	}

	// view is the weapon model (only visible from inside body)
	view = gEngfuncs.GetViewModel();

	// transform the view offset by the model's matrix to get the offset from
	// model origin for the view
	bob = V_CalcBob( pparams );

	// refresh position
	VectorCopy( pparams->simorg, pparams->vieworg );
	pparams->vieworg[2] += bob ;

	sprinting = false;
	if( !( g_iPlayerMoveFlags & PM_PLAYER_SPRINT_DISABLED ) &&
		pparams->cmd && ( pparams->cmd->buttons & IN_RUN ) &&
		( pparams->cmd->buttons & IN_FORWARD ) && pparams->cmd->forwardmove > 0.0f &&
		pparams->onground != -1 && pparams->waterlevel == 0 )
	{
		if( pparams->simvel[0] * pparams->simvel[0] + pparams->simvel[1] * pparams->simvel[1] > ( 120.0f * 120.0f ) )
		{
			sprinting = true;
		}
	}
	if( sprinting && !sprintSoundActive && pparams->health > 0 )
		PlaySound( "player/movement_sprint.wav", 0.48f );
	sprintSoundActive = sprinting;
	VectorAdd( pparams->vieworg, pparams->viewheight, pparams->vieworg );

	if( pparams->health <= 0 )
	{
		VectorCopy( dead_viewangles, pparams->viewangles );
	}
	else
	{
		VectorCopy( pparams->cl_viewangles, pparams->viewangles );
	}

	gEngfuncs.V_CalcShake();
	gEngfuncs.V_ApplyShake( pparams->vieworg, pparams->viewangles, 1.0f );

	// never let view origin sit exactly on a node line, because a water plane can
	// dissapear when viewed with the eye exactly on it.
	// FIXME, we send origin at 1/128 now, change this?
	// the server protocol only specifies to 1/16 pixel, so add 1/32 in each axis
	pparams->vieworg[0] += 1.0f / 32.0f;
	pparams->vieworg[1] += 1.0f / 32.0f;
	pparams->vieworg[2] += 1.0f / 32.0f;

	// Check for problems around water, move the viewer artificially if necessary 
	// -- this prevents drawing errors in GL due to waves

	waterOffset = 0;
	if( pparams->waterlevel >= 2 )
	{
		int contents, waterDist, waterEntity;
		vec3_t point;
		waterDist = cl_waterdist->value;

		if( pparams->hardware )
		{
			waterEntity = gEngfuncs.PM_WaterEntity( pparams->simorg );
			if( waterEntity >= 0 && waterEntity < pparams->max_entities )
			{
				pwater = gEngfuncs.GetEntityByIndex( waterEntity );
				if( pwater && ( pwater->model != NULL ) )
				{
					waterDist += ( pwater->curstate.scale * 16.0f );	// Add in wave height
				}
			}
		}
		else
		{
			// waterEntity = 0;	// Don't need this in software
		}
	
		VectorCopy( pparams->vieworg, point );

		// Eyes are above water, make sure we're above the waves
		if( pparams->waterlevel == 2 )	
		{
			point[2] -= waterDist;
			for( i = 0; i < waterDist; i++ )
			{
				contents = gEngfuncs.PM_PointContents( point, NULL );
				if( contents > CONTENTS_WATER )
					break;
				point[2] += 1;
			}
			waterOffset = ( point[2] + waterDist ) - pparams->vieworg[2];
		}
		else
		{
			// eyes are under water.  Make sure we're far enough under
			point[2] += waterDist;

			for( i = 0; i < waterDist; i++ )
			{
				contents = gEngfuncs.PM_PointContents( point, NULL );
				if( contents <= CONTENTS_WATER )
					break;
				point[2] -= 1;
			}
			waterOffset = ( point[2] - waterDist ) - pparams->vieworg[2];
		}
	}

	pparams->vieworg[2] += waterOffset;

	V_CalcViewRoll( pparams );

	V_AddIdle( pparams );

	// offsets
	if( pparams->health <= 0 )
	{
		VectorCopy( dead_viewangles, angles );
	}
	else
	{
		VectorCopy( pparams->cl_viewangles, angles );
	}

	AngleVectors( angles, pparams->forward, pparams->right, pparams->up );

	// don't allow cheats in multiplayer
	if( pparams->maxclients <= 1 )
	{
		for( i = 0; i < 3; i++ )
		{
			pparams->vieworg[i] += scr_ofsx->value*pparams->forward[i] + scr_ofsy->value*pparams->right[i] + scr_ofsz->value*pparams->up[i];
		}
	}

	// Treating cam_ofs[2] as the distance
	if( CL_IsThirdPerson() )
	{
		vec3_t ofs;

		ofs[0] = ofs[1] = ofs[2] = 0.0f;

		CL_CameraOffset( (float *)&ofs );

		VectorCopy( ofs, camAngles );
		camAngles[ROLL]	= 0;

		AngleVectors( camAngles, camForward, camRight, camUp );

		for( i = 0; i < 3; i++ )
		{
			pparams->vieworg[i] += -ofs[2] * camForward[i];
		}
	}

	// Give gun our viewangles
	if( pparams->health <= 0 )
	{
		VectorCopy( dead_viewangles, view->angles );
	}
	else
	{
		VectorCopy( pparams->cl_viewangles, view->angles );
	}

	// set up gun position
	V_CalcGunAngle( pparams );

	// Reset viewmodel render state to defaults (resets any previous ADS/scope hiding).
	view->curstate.rendermode = kRenderNormal;
	view->curstate.renderamt = 255;

	// Use predicted origin as view origin.
	VectorCopy( pparams->simorg, view->origin );      
	view->origin[2] += waterOffset;
	VectorAdd( view->origin, pparams->viewheight, view->origin );

	// Let the viewmodel shake at about 10% of the amplitude
	gEngfuncs.V_ApplyShake( view->origin, view->angles, 0.9f );

	for( i = 0; i < 3; i++ )
	{
		view->origin[i] += bob * 0.4f * pparams->forward[i];
	}
	view->origin[2] += bob;

	// throw in a little tilt.
	view->angles[YAW] -= bob * 0.5f;
	view->angles[ROLL] -= bob * 1.0f;
	view->angles[PITCH] -= bob * 0.3f;

	// pushing the view origin down off of the same X/Z plane as the ent's origin will give the
	// gun a very nice 'shifting' effect when the player looks up/down. If there is a problem
	// with view model distortion, this may be a cause. (SJB). 
	view->origin[2] -= 1.0f;

	// ---- Determine which ADS group the current viewmodel belongs to ----
	const char *pViewmodelName = ( view->model && view->model->name ) ? view->model->name : "";

	// Pistols: Glock, Taurus, Python, Shotgun – simple viewmodel slide.
	const qboolean pistolAdsActive = ( HUD_GetFOV() > 0 ) &&
		( !stricmp( pViewmodelName, "models/v_9mmhandgun.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_taurus.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_357.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_shotgun.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_9mmar.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_ap9.mdl" ) );

	// Snipers / crossbow: slide + scope hide effect.
	const qboolean sniperAdsActive = ( HUD_GetFOV() > 0 ) &&
		( !stricmp( pViewmodelName, "models/v_hkg36.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_mosin.mdl" ) ||
		  !stricmp( pViewmodelName, "models/v_crossbow.mdl" ) );

	float flDt = pparams->frametime;

	// ---- Pistol ADS blend ----
	const float pistolAdsTarget = pistolAdsActive ? 1.0f : 0.0f;
	if( flDt > 0.0f )
	{
		const float flAlpha = 1.0f - expf( -PISTOL_ADS_VIEWMODEL_EASE_RATE * flDt );
		pistolAdsBlend += ( pistolAdsTarget - pistolAdsBlend ) * flAlpha;
	}
	if( fabsf( pistolAdsBlend - pistolAdsTarget ) < 0.001f )
		pistolAdsBlend = pistolAdsTarget;

	if( pistolAdsBlend > 0.0f )
	{
		// Select per-pistol offsets so each weapon can be tuned independently.
		float flAdsX, flAdsY, flAdsZ;
		float flAdsPitch, flAdsYaw, flAdsRoll;

		if( !stricmp( pViewmodelName, "models/v_taurus.mdl" ) )
		{
			flAdsX = TAURUS_ADS_VIEWMODEL_X;
			flAdsY = TAURUS_ADS_VIEWMODEL_Y;
			flAdsZ = TAURUS_ADS_VIEWMODEL_Z;
			flAdsPitch = TAURUS_ADS_VIEWMODEL_PITCH;
			flAdsYaw = TAURUS_ADS_VIEWMODEL_YAW;
			flAdsRoll = TAURUS_ADS_VIEWMODEL_ROLL;
		}
		else if( !stricmp( pViewmodelName, "models/v_357.mdl" ) )
		{
			flAdsX = PYTHON_ADS_VIEWMODEL_X;
			flAdsY = PYTHON_ADS_VIEWMODEL_Y;
			flAdsZ = PYTHON_ADS_VIEWMODEL_Z;
			flAdsPitch = PYTHON_ADS_VIEWMODEL_PITCH;
			flAdsYaw = PYTHON_ADS_VIEWMODEL_YAW;
			flAdsRoll = PYTHON_ADS_VIEWMODEL_ROLL;
		}
		else if( !stricmp( pViewmodelName, "models/v_shotgun.mdl" ) )
		{
			flAdsX = SHOTGUN_ADS_VIEWMODEL_X;
			flAdsY = SHOTGUN_ADS_VIEWMODEL_Y;
			flAdsZ = SHOTGUN_ADS_VIEWMODEL_Z;
			flAdsPitch = SHOTGUN_ADS_VIEWMODEL_PITCH;
			flAdsYaw = SHOTGUN_ADS_VIEWMODEL_YAW;
			flAdsRoll = SHOTGUN_ADS_VIEWMODEL_ROLL;
		}
		else if( !stricmp( pViewmodelName, "models/v_9mmar.mdl" ) )
		{
			flAdsX = MP5_ADS_VIEWMODEL_X;
			flAdsY = MP5_ADS_VIEWMODEL_Y;
			flAdsZ = MP5_ADS_VIEWMODEL_Z;
			flAdsPitch = MP5_ADS_VIEWMODEL_PITCH;
			flAdsYaw = MP5_ADS_VIEWMODEL_YAW;
			flAdsRoll = MP5_ADS_VIEWMODEL_ROLL;
		}
		else if( !stricmp( pViewmodelName, "models/v_ap9.mdl" ) )
		{
			flAdsX = AP9_ADS_VIEWMODEL_X;
			flAdsY = AP9_ADS_VIEWMODEL_Y;
			flAdsZ = AP9_ADS_VIEWMODEL_Z;
			flAdsPitch = AP9_ADS_VIEWMODEL_PITCH;
			flAdsYaw = AP9_ADS_VIEWMODEL_YAW;
			flAdsRoll = AP9_ADS_VIEWMODEL_ROLL;
		}
		else // Glock (v_9mmhandgun.mdl)
		{
			flAdsX = GLOCK_ADS_VIEWMODEL_X;
			flAdsY = GLOCK_ADS_VIEWMODEL_Y;
			flAdsZ = GLOCK_ADS_VIEWMODEL_Z;
			flAdsPitch = GLOCK_ADS_VIEWMODEL_PITCH;
			flAdsYaw = GLOCK_ADS_VIEWMODEL_YAW;
			flAdsRoll = GLOCK_ADS_VIEWMODEL_ROLL;
		}

		for( i = 0; i < 3; ++i )
		{
			view->origin[i] += pparams->forward[i] * flAdsX * pistolAdsBlend;
			view->origin[i] += pparams->right[i]   * flAdsY * pistolAdsBlend;
			view->origin[i] += pparams->up[i]      * flAdsZ * pistolAdsBlend;
		}

		view->angles[PITCH] += flAdsPitch * pistolAdsBlend;
		view->angles[YAW]   += flAdsYaw   * pistolAdsBlend;
		view->angles[ROLL]  += flAdsRoll  * pistolAdsBlend;
	}

	// ---- Sniper / crossbow ADS blend ----
	const float sniperAdsTarget = sniperAdsActive ? 1.0f : 0.0f;
	if( flDt > 0.0f )
	{
		const float flAlpha = 1.0f - expf( -SNIPER_ADS_VIEWMODEL_EASE_RATE * flDt );
		g_flSniperAdsBlend += ( sniperAdsTarget - g_flSniperAdsBlend ) * flAlpha;
	}
	if( fabsf( g_flSniperAdsBlend - sniperAdsTarget ) < 0.001f )
		g_flSniperAdsBlend = sniperAdsTarget;

	if( g_flSniperAdsBlend > 0.0f )
	{
		for( i = 0; i < 3; ++i )
		{
			view->origin[i] += pparams->forward[i] * SNIPER_ADS_VIEWMODEL_X * g_flSniperAdsBlend;
			view->origin[i] += pparams->right[i]   * SNIPER_ADS_VIEWMODEL_Y * g_flSniperAdsBlend;
			view->origin[i] += pparams->up[i]      * SNIPER_ADS_VIEWMODEL_Z * g_flSniperAdsBlend;
		}

		view->angles[PITCH] += SNIPER_ADS_VIEWMODEL_PITCH * g_flSniperAdsBlend;
		view->angles[YAW]   += SNIPER_ADS_VIEWMODEL_YAW   * g_flSniperAdsBlend;
		view->angles[ROLL]  += SNIPER_ADS_VIEWMODEL_ROLL  * g_flSniperAdsBlend;

		// Hide the viewmodel while the blend is near the mid-point.
		// Entering ADS:  blend rises 0→1, hide from 0.5 upward (gun slid away).
		// Exiting ADS:   blend falls 1→0, hide until 0.5 (gun not yet back).
		if( g_flSniperAdsBlend >= SNIPER_ADS_HIDE_THRESHOLD )
		{
			// Instead of clearing the model, which causes the engine to skip the pass that
			// clears muzzeflash effects (leading to delayed flashes), we simply hide it 
			// using render properties. This ensures the flash is "consumed" on time.
			view->curstate.rendermode = kRenderTransTexture;
			view->curstate.renderamt = 0;
		}
	}

	// Smooth transition for sprinting state
	const float sprintTarget = sprinting ? 1.0f : 0.0f;
	if( flDt > 0.0f )
	{
		const float flAlpha = 1.0f - expf( -VIEWMODEL_SPRINT_LERP * flDt );
		sprintProgress += ( sprintTarget - sprintProgress ) * flAlpha;
	}
	if( fabsf( sprintProgress - sprintTarget ) < 0.001f )
	{
		sprintProgress = sprintTarget;
	}

	if( sprintProgress > 0.0f )
	{
		view->angles[PITCH] -= sprintProgress * VIEWMODEL_SPRINT_TILT;
		
		for( i = 0; i < 3; ++i )
		{
			view->origin[i] += pparams->forward[i] * VIEWMODEL_SPRINT_X * sprintProgress;
			view->origin[i] += pparams->right[i] * VIEWMODEL_SPRINT_Y * sprintProgress;
			view->origin[i] += pparams->up[i] * VIEWMODEL_SPRINT_Z * sprintProgress;
		}
	}

	V_AddViewModelSway( pparams, view, ( pistolAdsBlend > g_flSniperAdsBlend ) ? pistolAdsBlend : g_flSniperAdsBlend );

	// fudge position around to keep amount of weapon visible
	// roughly equal with different FOV
	if( pparams->viewsize == 110.0f )
	{
		view->origin[2] += 1.0f;
	}
	else if( pparams->viewsize == 100.0f )
	{
		view->origin[2] += 2.0f;
	}
	else if( pparams->viewsize == 90.0f )
	{
		view->origin[2] += 1.0f;
	}
	else if( pparams->viewsize == 80.0f )
	{
		view->origin[2] += 0.5f;
	}

	// Add in the punchangle, if any
	VectorAdd( pparams->viewangles, pparams->punchangle, pparams->viewangles );

	// Include client side punch, too
	V_ApplyQueuedWeaponRecoil( pparams->frametime );
	VectorAdd( pparams->viewangles, (float *)&g_ev_punchangle, pparams->viewangles );
	V_ApplyMeleeViewShake( pparams->frametime, pparams->viewangles );

	V_DropPunchAngle( pparams->frametime, (float *)&g_ev_punchangle );

	// smooth out stair step ups
#if 1
	if( !pparams->smoothing && pparams->onground && pparams->simorg[2] - oldz > 0.0f )
	{
		float steptime;

		steptime = pparams->time - lasttime;

		if( steptime < 0 )
		//FIXME		I_Error( "steptime < 0" );
			steptime = 0;

		oldz += steptime * 150.0f;
		if( oldz > pparams->simorg[2] )
			oldz = pparams->simorg[2];
		if( pparams->simorg[2] - oldz > 18.0f )
			oldz = pparams->simorg[2]- 18.0f;
		pparams->vieworg[2] += oldz - pparams->simorg[2];
		view->origin[2] += oldz - pparams->simorg[2];
	}
	else
	{
		oldz = pparams->simorg[2];
	}
#endif
	{
		static float lastorg[3];
		vec3_t delta;

		VectorSubtract( pparams->simorg, lastorg, delta );

		if( Length( delta ) != 0.0f )
		{
			VectorCopy( pparams->simorg, ViewInterp.Origins[ViewInterp.CurrentOrigin & ORIGIN_MASK] );
			ViewInterp.OriginTime[ViewInterp.CurrentOrigin & ORIGIN_MASK] = pparams->time;
			ViewInterp.CurrentOrigin++;

			VectorCopy( pparams->simorg, lastorg );
		}
	}

	// Smooth out whole view in multiplayer when on trains, lifts
	if( cl_vsmoothing && cl_vsmoothing->value &&
		( pparams->smoothing && ( pparams->maxclients > 1 ) ) )
	{
		int foundidx;
		float t;

		if( cl_vsmoothing->value < 0.0f )
		{
			gEngfuncs.Cvar_SetValue( "cl_vsmoothing", 0.0f );
		}

		t = pparams->time - cl_vsmoothing->value;

		for( i = 1; i < ORIGIN_MASK; i++ )
		{
			foundidx = ViewInterp.CurrentOrigin - 1 - i;
			if( ViewInterp.OriginTime[foundidx & ORIGIN_MASK] <= t )
				break;
		}

		if( i < ORIGIN_MASK && ViewInterp.OriginTime[foundidx & ORIGIN_MASK] != 0.0f )
		{
			// Interpolate
			vec3_t delta;
			double frac;
			double dt;
			vec3_t neworg;

			dt = ViewInterp.OriginTime[( foundidx + 1 ) & ORIGIN_MASK] - ViewInterp.OriginTime[foundidx & ORIGIN_MASK];
			if( dt > 0.0 )
			{
				frac = ( t - ViewInterp.OriginTime[foundidx & ORIGIN_MASK] ) / dt;
				frac = Q_min( 1.0, frac );
				VectorSubtract( ViewInterp.Origins[( foundidx + 1 ) & ORIGIN_MASK], ViewInterp.Origins[foundidx & ORIGIN_MASK], delta );
				VectorMA( ViewInterp.Origins[foundidx & ORIGIN_MASK], frac, delta, neworg );

				// Dont interpolate large changes
				if( Length( delta ) < 64.0f )
				{
					VectorSubtract( neworg, pparams->simorg, delta );

					VectorAdd( pparams->simorg, delta, pparams->simorg );
					VectorAdd( pparams->vieworg, delta, pparams->vieworg );
					VectorAdd( view->origin, delta, view->origin );
				}
			}
		}
	}

	// Store off v_angles before munging for third person
	v_angles = pparams->viewangles;
	v_client_aimangles = pparams->cl_viewangles;
	v_lastAngles = pparams->viewangles;
	//v_cl_angles = pparams->cl_viewangles;	// keep old user mouse angles !
	if( CL_IsThirdPerson() )
	{
		VectorCopy( camAngles, pparams->viewangles );
	}

	// Apply this at all times
	{
		float pitch = pparams->viewangles[0];

		// Normalize angles
		if( pitch > 180.0f )
			pitch -= 360.0f;
		else if( pitch < -180.0f )
			pitch += 360.0f;

		// Player pitch is inverted
		pitch /= -3.0f;

		// Slam local player's pitch value
		ent->angles[0] = pitch;
		ent->curstate.angles[0] = pitch;
		ent->prevstate.angles[0] = pitch;
		ent->latched.prevangles[0] = pitch;
	}

	// override all previous settings if the viewent isn't the client
	if( pparams->viewentity > pparams->maxclients )
	{
		cl_entity_t *viewentity;
		viewentity = gEngfuncs.GetEntityByIndex( pparams->viewentity );
		if( viewentity )
		{
			VectorCopy( viewentity->origin, pparams->vieworg );
			VectorCopy( viewentity->angles, pparams->viewangles );

			// Store off overridden viewangles
			v_angles = pparams->viewangles;
		}
	}

	if( cl_viewbob && cl_viewbob->value )
	{
		VectorCopy( view->origin, view->curstate.origin );
		VectorCopy( view->origin, view->latched.prevorigin );
		VectorCopy( view->angles, view->curstate.angles );
		VectorCopy( view->angles, view->latched.prevangles );
	}

	lasttime = pparams->time;

	v_origin = pparams->vieworg;
}

void V_SmoothInterpolateAngles( float * startAngle, float * endAngle, float * finalAngle, float degreesPerSec )
{
	float absd, frac, d, threshhold;

	NormalizeAngles( startAngle );
	NormalizeAngles( endAngle );

	for( int i = 0; i < 3; i++ )
	{
		d = endAngle[i] - startAngle[i];

		if( d > 180.0f )
		{
			d -= 360.0f;
		}
		else if( d < -180.0f )
		{
			d += 360.0f;
		}

		absd = fabs( d );

		if( absd > 0.01f )
		{
			frac = degreesPerSec * v_frametime;

			threshhold= degreesPerSec / 4.0f;

			if( absd < threshhold )
			{
				float h = absd / threshhold;
				h *= h;
				frac *= h;  // slow down last degrees
			}

			if( frac > absd )
			{
				finalAngle[i] = endAngle[i];
			}
			else
			{
				if( d > 0.0f )
					finalAngle[i] = startAngle[i] + frac;
				else
					finalAngle[i] = startAngle[i] - frac;
			}
		}
		else
		{
			finalAngle[i] = endAngle[i];
		}
	}

	NormalizeAngles( finalAngle );
}

// Get the origin of the Observer based around the target's position and angles
void V_GetChaseOrigin( float * angles, float * origin, float distance, float * returnvec )
{
	vec3_t vecEnd;
	vec3_t forward;
	vec3_t vecStart;
	pmtrace_t *trace = 0;
	int maxLoops = 8;

	int ignoreent = -1;	// first, ignore no entity

	cl_entity_t *ent = NULL;

	// Trace back from the target using the player's view angles
	AngleVectors( angles, forward, NULL, NULL );

	VectorScale( forward, -1, forward );

	VectorCopy( origin, vecStart );

	VectorMA( vecStart, distance , forward, vecEnd );

	while( maxLoops > 0 )
	{
		trace = gEngfuncs.PM_TraceLine( vecStart, vecEnd, PM_TRACELINE_PHYSENTSONLY, 2, ignoreent );

		// WARNING! trace->ent is is the number in physent list not the normal entity number

		if( trace->ent <= 0)
			break;	// we hit the world or nothing, stop trace

		ent = gEngfuncs.GetEntityByIndex( PM_GetPhysEntInfo( trace->ent ) );

		if( ent == NULL )
			break;

		// hit non-player solid BSP , stop here
		if( ent->curstate.solid == SOLID_BSP && !ent->player ) 
			break;

		// if close enought to end pos, stop, otherwise continue trace
		if( Distance( trace->endpos, vecEnd ) < 1.0f )
		{
			break;
		}
		else
		{
			ignoreent = trace->ent;	// ignore last hit entity
			VectorCopy( trace->endpos, vecStart );
		}

		maxLoops--;
	}
	assert( trace );
/*	if( ent )
	{
		gEngfuncs.Con_Printf( "Trace loops %i , entity %i, model %s, solid %i\n",(8-maxLoops),ent->curstate.number, ent->model->name , ent->curstate.solid );
	} */

	VectorMA( trace->endpos, 4, trace->plane.normal, returnvec );

	v_lastDistance = Distance( trace->endpos, origin );	// real distance without offset
}

/*void V_GetDeathCam( cl_entity_t * ent1, cl_entity_t * ent2, float * angle, float * origin )
{
	float newAngle[3]; float newOrigin[3];

	float distance = 168.0f;

	v_lastDistance += v_frametime * 96.0f;	// move unit per seconds back

	if( v_resetCamera )
		v_lastDistance = 64.0f;

	if( distance > v_lastDistance )
		distance = v_lastDistance;

	VectorCopy( ent1->origin, newOrigin );

	if( ent1->player )
		newOrigin[2] += 17.0f; // head level of living player

	// get new angle towards second target
	if( ent2 )
	{
		VectorSubtract( ent2->origin, ent1->origin, newAngle );
		VectorAngles( newAngle, newAngle );
		newAngle[0] = -newAngle[0];
	}
	else
	{
		// if no second target is given, look down to dead player
		newAngle[0] = 90.0f;
		newAngle[1] = 0.0f;
		newAngle[2] = 0.0f;
	}

	// and smooth view
	V_SmoothInterpolateAngles( v_lastAngles, newAngle, angle, 120.0f );
	
	V_GetChaseOrigin( angle, newOrigin, distance, origin );

	VectorCopy( angle, v_lastAngles );
}*/

void V_GetSingleTargetCam( cl_entity_t * ent1, float * angle, float * origin )
{
	float newAngle[3]; float newOrigin[3];

	int flags = gHUD.m_Spectator.m_iObserverFlags;

	// see is target is a dead player
	qboolean deadPlayer = ent1->player && ( ent1->curstate.solid == SOLID_NOT );

	float dfactor = ( flags & DRC_FLAG_DRAMATIC ) ? -1.0f : 1.0f;

	float distance = 112.0f + ( 16.0f * dfactor ); // get close if dramatic;

	// go away in final scenes or if player just died
	if( flags & DRC_FLAG_FINAL )
		distance *= 2.0f;	
	else if( deadPlayer )
		distance *= 1.5f;	

	// let v_lastDistance float smoothly away
	v_lastDistance += v_frametime * 32.0f;	// move unit per seconds back

	if( distance > v_lastDistance )
		distance = v_lastDistance;

	VectorCopy( ent1->origin, newOrigin );

	if( ent1->player )
	{
		if( deadPlayer )  
			newOrigin[2] += 2.0f;	//laying on ground
		else
			newOrigin[2] += 17.0f; // head level of living player
	}
	else
		newOrigin[2]+= 8.0f;	// object, tricky, must be above bomb in CS

	// we have no second target, choose view direction based on
	// show front of primary target
	VectorCopy( ent1->angles, newAngle );

	// show dead players from front, normal players back
	if( flags & DRC_FLAG_FACEPLAYER )
		newAngle[1] += 180.0f;

	newAngle[0] += 12.5f * dfactor; // lower angle if dramatic

	// if final scene (bomb), show from real high pos
	if( flags & DRC_FLAG_FINAL )
		newAngle[0] = 22.5f; 

	// choose side of object/player			
	if( flags & DRC_FLAG_SIDE )
		newAngle[1] += 22.5f;
	else
		newAngle[1] -= 22.5f;

	V_SmoothInterpolateAngles( v_lastAngles, newAngle, angle, 120.0f );

	// HACK, if player is dead don't clip against his dead body, can't check this
	V_GetChaseOrigin( angle, newOrigin, distance, origin );
}

float MaxAngleBetweenAngles( float *a1, float *a2 )
{
	float d, maxd = 0.0f;

	NormalizeAngles( a1 );
	NormalizeAngles( a2 );

	for( int i = 0; i < 3; i++ )
	{
		d = a2[i] - a1[i];
		if( d > 180.0f )
		{
			d -= 360.0f;
		}
		else if( d < -180.0f )
		{	
			d += 360.0f;
		}

		d = fabs( d );

		if( d > maxd )
			maxd = d;
	}

	return maxd;
}

void V_GetDoubleTargetsCam( cl_entity_t *ent1, cl_entity_t *ent2, float *angle, float *origin )
{
	float newAngle[3], newOrigin[3], tempVec[3];

	int flags = gHUD.m_Spectator.m_iObserverFlags;

	float dfactor = ( flags & DRC_FLAG_DRAMATIC ) ? -1.0f : 1.0f;

	float distance = 112.0f + ( 16.0f * dfactor ); // get close if dramatic;

	// go away in final scenes or if player just died
	if( flags & DRC_FLAG_FINAL )
		distance *= 2.0f;	

	// let v_lastDistance float smoothly away
	v_lastDistance += v_frametime * 32.0f;	// move unit per seconds back

	if( distance > v_lastDistance )
		distance = v_lastDistance;

	VectorCopy( ent1->origin, newOrigin );

	if( ent1->player )
		newOrigin[2] += 17.0f; // head level of living player
	else
		newOrigin[2] += 8.0f;	// object, tricky, must be above bomb in CS

	// get new angle towards second target
	VectorSubtract( ent2->origin, ent1->origin, newAngle );

	VectorAngles( newAngle, newAngle );
	newAngle[0] = -newAngle[0];

	// set angle diffrent in Dramtaic scenes
	newAngle[0] += 12.5f * dfactor; // lower angle if dramatic

	if( flags & DRC_FLAG_SIDE )
		newAngle[1] += 22.5f;
	else
		newAngle[1] -= 22.5f;

	float d = MaxAngleBetweenAngles( v_lastAngles, newAngle );

	if( ( d < v_cameraFocusAngle) && ( v_cameraMode == CAM_MODE_RELAX ) )
	{
		// difference is to small and we are in relax camera mode, keep viewangles
		VectorCopy( v_lastAngles, newAngle );
	}
	else if( ( d < v_cameraRelaxAngle ) && ( v_cameraMode == CAM_MODE_FOCUS ) )
	{
		// we catched up with our target, relax again
		v_cameraMode = CAM_MODE_RELAX;
	}
	else
	{
		// target move too far away, focus camera again
		v_cameraMode = CAM_MODE_FOCUS;
	}

	// and smooth view, if not a scene cut
	if( v_resetCamera || ( v_cameraMode == CAM_MODE_RELAX ) )
	{
		VectorCopy( newAngle, angle );
	}
	else
	{
		V_SmoothInterpolateAngles( v_lastAngles, newAngle, angle, 180.0f );
	}

	V_GetChaseOrigin( newAngle, newOrigin, distance, origin );

	// move position up, if very close at target
	if( v_lastDistance < 64.0f )
		origin[2] += 16.0f * ( 1.0f - ( v_lastDistance / 64.0f ) );

	// calculate angle to second target
	VectorSubtract( ent2->origin, origin, tempVec );
	VectorAngles( tempVec, tempVec );
	tempVec[0] = -tempVec[0];

	/* take middle between two viewangles
	InterpolateAngles( newAngle, tempVec, newAngle, 0.5f ); */
}

void V_GetDirectedChasePosition(cl_entity_t *ent1, cl_entity_t *ent2,float *angle, float *origin)
{
	if( v_resetCamera )
	{
		v_lastDistance = 4096.0f;
		// v_cameraMode = CAM_MODE_FOCUS;
	}

	if( ( ent2 == (cl_entity_t*)0xFFFFFFFF ) || ( ent1->player && ( ent1->curstate.solid == SOLID_NOT ) ) )
	{
		// we have no second target or player just died
		V_GetSingleTargetCam( ent1, angle, origin );
	}
	else if( ent2 )
	{
		// keep both target in view
		V_GetDoubleTargetsCam( ent1, ent2, angle, origin );
	}
	else
	{
		// second target disappeard somehow (dead)

		// keep last good viewangle
		float newOrigin[3];

		int flags = gHUD.m_Spectator.m_iObserverFlags;

		float dfactor = ( flags & DRC_FLAG_DRAMATIC ) ? -1.0f : 1.0f;

		float distance = 112.0f + ( 16.0f * dfactor ); // get close if dramatic;

		// go away in final scenes or if player just died
		if( flags & DRC_FLAG_FINAL )
			distance *= 2.0f;	

		// let v_lastDistance float smoothly away
		v_lastDistance+= v_frametime * 32.0f;	// move unit per seconds back

		if( distance > v_lastDistance )
			distance = v_lastDistance;

		VectorCopy( ent1->origin, newOrigin );

		if( ent1->player )
			newOrigin[2] += 17.0f; // head level of living player
		else
			newOrigin[2] += 8.0f;	// object, tricky, must be above bomb in CS

		V_GetChaseOrigin( angle, newOrigin, distance, origin );
	}

	VectorCopy( angle, v_lastAngles );
}

void V_GetChasePos( int target, float *cl_angles, float *origin, float *angles )
{
	cl_entity_t *ent = NULL;

	if( target ) 
	{
		ent = gEngfuncs.GetEntityByIndex( target );
	}
	
	if( !ent )
	{
		// just copy a save in-map position
		VectorCopy( vJumpAngles, angles );
		VectorCopy( vJumpOrigin, origin );
		return;
	}

	if( gHUD.m_Spectator.m_autoDirector->value )
	{
		if( g_iUser3 )
			V_GetDirectedChasePosition( ent, gEngfuncs.GetEntityByIndex( g_iUser3 ),
				angles, origin );
		else
			V_GetDirectedChasePosition( ent, (cl_entity_t*)0xFFFFFFFF,
				angles, origin );
	}
	else
	{
		if( cl_angles == NULL )	// no mouse angles given, use entity angles ( locked mode )
		{
			VectorCopy( ent->angles, angles);
			angles[0] *= -1.0f;
		}
		else
			VectorCopy( cl_angles, angles );

		VectorCopy( ent->origin, origin );

		origin[2] += 28.0f; // DEFAULT_VIEWHEIGHT - some offset

		V_GetChaseOrigin( angles, origin, cl_chasedist->value, origin );
	}

	v_resetCamera = false;	
}

void V_ResetChaseCam()
{
	v_resetCamera = true;
}

void V_GetInEyePos( int target, float *origin, float *angles )
{
	if( !target )
	{
		// just copy a save in-map position
		VectorCopy ( vJumpAngles, angles );
		VectorCopy ( vJumpOrigin, origin );
		return;
	};

	cl_entity_t *ent = gEngfuncs.GetEntityByIndex( target );

	if( !ent )
		return;

	VectorCopy( ent->origin, origin );
	VectorCopy( ent->angles, angles );

	angles[PITCH] *= -3.0f;	// see CL_ProcessEntityUpdate()

	if( ent->curstate.solid == SOLID_NOT )
	{
		angles[ROLL] = 80.0f;	// dead view angle
		origin[2] += -8.0f; // PM_DEAD_VIEWHEIGHT
	}
	else if( ent->curstate.usehull == 1 )
		origin[2] += 12.0f; // VEC_DUCK_VIEW;
	else
		// exacty eye position can't be caluculated since it depends on
		// client values like cl_bobcycle, this offset matches the default values
		origin[2] += 28.0f; // DEFAULT_VIEWHEIGHT
}

void V_GetMapFreePosition( float *cl_angles, float *origin, float *angles )
{
	vec3_t forward;
	vec3_t zScaledTarget;

	VectorCopy( cl_angles, angles );

	// modify angles since we don't wanna see map's bottom
	angles[0] = 51.25f + 38.75f * ( angles[0] / 90.0f );

	zScaledTarget[0] = gHUD.m_Spectator.m_mapOrigin[0];
	zScaledTarget[1] = gHUD.m_Spectator.m_mapOrigin[1];
	zScaledTarget[2] = gHUD.m_Spectator.m_mapOrigin[2] * ( ( 90.0f - angles[0] ) / 90.0f );

	AngleVectors( angles, forward, NULL, NULL );

	VectorNormalize( forward );

	VectorMA( zScaledTarget, -( 4096.0f / gHUD.m_Spectator.m_mapZoom ), forward, origin );
}

void V_GetMapChasePosition( int target, float *cl_angles, float *origin, float *angles )
{
	vec3_t forward;

	if( target )
	{
		cl_entity_t *ent = gEngfuncs.GetEntityByIndex( target );

		if( gHUD.m_Spectator.m_autoDirector->value )
		{
			// this is done to get the angles made by director mode
			V_GetChasePos( target, cl_angles, origin, angles );
			VectorCopy( ent->origin, origin );

			// keep fix chase angle horizontal
			angles[0] = 45.0f;
		}
		else
		{
			VectorCopy( cl_angles, angles );
			VectorCopy( ent->origin, origin );

			// modify angles since we don't wanna see map's bottom
			angles[0] = 51.25f + 38.75f * ( angles[0] / 90.0f );
		}
	}
	else
	{
		// keep out roaming position, but modify angles
		VectorCopy( cl_angles, angles );
		angles[0] = 51.25f + 38.75f * ( angles[0] / 90.0f );
	}

	origin[2] *= ( ( 90.0f - angles[0] ) / 90.0f );
	angles[2] = 0.0f;	// don't roll angle (if chased player is dead)

	AngleVectors( angles, forward, NULL, NULL );

	VectorNormalize( forward );

	VectorMA( origin, -1536.0f, forward, origin ); 
}

int V_FindViewModelByWeaponModel( int weaponindex )
{
	static const char *modelmap[][2] =
	{
		{ "models/p_crossbow.mdl",	"models/v_crossbow.mdl" },
		{ "models/p_crowbar.mdl",	"models/v_umbrella.mdl" },
		{ "models/w_chainsaw.mdl",	"models/v_chainsaw.mdl" },
		{ "models/p_gauss.mdl",		"models/v_gauss.mdl" },
		{ "models/p_9mmhandgun.mdl",	"models/v_9mmhandgun.mdl" },
		{ "models/p_grenade.mdl",	"models/v_grenade.mdl" },
		{ "models/p_hgun.mdl",		"models/v_hgun.mdl" },
		{ "models/p_9mmAR.mdl",		"models/v_9mmar.mdl" },
		{ "models/p_357.mdl",		"models/v_357.mdl" },
		{ "models/p_rpg.mdl",		"models/v_rpg.mdl" },
		{ "models/p_shotgun.mdl",	"models/v_shotgun.mdl" },
		{ "models/p_squeak.mdl",	"models/v_squeak.mdl" },
		{ "models/p_tripmine.mdl",	"models/v_tripmine.mdl" },
		{ "models/p_satchel_radio.mdl",	"models/v_satchel_radio.mdl" },
		{ "models/p_satchel.mdl",	"models/v_satchel.mdl" },
		{ "models/p_ap9.mdl",		"models/v_ap9.mdl" },
		{ "models/p_hkg36.mdl",		"models/v_hkg36.mdl" },
		{ "models/p_shovel.mdl",	"models/v_shovel.mdl" },
		{ "models/p_sniper.mdl",	"models/v_tfc_sniper.mdl" },
		{ "models/p_taurus.mdl",	"models/v_taurus.mdl" },
		{ "models/p_tfac.mdl",		"models/v_tfac.mdl" },
		{ "models/w_syringe.mdl",	"models/v_syringe.mdl" },
		{ "models/p_tnt.mdl",		"models/v_tnt.mdl" },
		{ NULL, NULL }
	};

	struct model_s *weaponModel = IEngineStudio.GetModelByIndex( weaponindex );

	if( weaponModel )
	{
		int len = strlen( weaponModel->name );
		int i = 0;

		while( modelmap[i][0] != NULL )
		{
			if( !strnicmp( weaponModel->name, modelmap[i][0], len ) )
			{
				return gEngfuncs.pEventAPI->EV_FindModelIndex( modelmap[i][1] );
			}
			i++;
		}

		return 0;
	}
	else
		return 0;
}

/*
==================
V_CalcSpectatorRefdef

==================
*/
void V_CalcSpectatorRefdef( struct ref_params_s * pparams )
{
	static vec3_t velocity( 0.0f, 0.0f, 0.0f );

	static int lastWeaponModelIndex = 0;
	static int lastViewModelIndex = 0;

	cl_entity_t *ent = gEngfuncs.GetEntityByIndex( g_iUser2 );

	pparams->onlyClientDraw = false;

	// refresh position
	VectorCopy( pparams->simorg, v_sim_org );

	// get old values
	VectorCopy( pparams->cl_viewangles, v_cl_angles );
	VectorCopy( pparams->viewangles, v_angles );
	VectorCopy( pparams->vieworg, v_origin );

	if( ( g_iUser1 == OBS_IN_EYE || gHUD.m_Spectator.m_pip->value == INSET_IN_EYE ) && ent )
	{
		// calculate player velocity
		float timeDiff = ent->curstate.msg_time - ent->prevstate.msg_time;

		if( timeDiff > 0 )
		{
			vec3_t distance;
			VectorSubtract( ent->prevstate.origin, ent->curstate.origin, distance );
			VectorScale( distance, 1 / timeDiff, distance );

			velocity[0] = velocity[0] * 0.9f + distance[0] * 0.1f;
			velocity[1] = velocity[1] * 0.9f + distance[1] * 0.1f;
			velocity[2] = velocity[2] * 0.9f + distance[2] * 0.1f;

			VectorCopy( velocity, pparams->simvel );
		}

		// predict missing client data and set weapon model ( in HLTV mode or inset in eye mode )
		if( gEngfuncs.IsSpectateOnly() )
		{
			V_GetInEyePos( g_iUser2, pparams->simorg, pparams->cl_viewangles );

			pparams->health = 1;

			cl_entity_t *gunModel = gEngfuncs.GetViewModel();

			if( lastWeaponModelIndex != ent->curstate.weaponmodel )
			{
				// weapon model changed
				lastWeaponModelIndex = ent->curstate.weaponmodel;
				lastViewModelIndex = V_FindViewModelByWeaponModel( lastWeaponModelIndex );
				if( lastViewModelIndex )
				{
					gEngfuncs.pfnWeaponAnim( 0, 0 ); // reset weapon animation
				}
				else
				{
					// model not found
					gunModel->model = NULL;	// disable weapon model
					lastWeaponModelIndex = lastViewModelIndex = 0;
				}
			}

			if( lastViewModelIndex )
			{
				gunModel->model = IEngineStudio.GetModelByIndex( lastViewModelIndex );
				gunModel->curstate.modelindex = lastViewModelIndex;
				gunModel->curstate.frame = 0;
				gunModel->curstate.colormap = 0; 
				gunModel->index = g_iUser2;
			}
			else
			{
				gunModel->model = NULL;	// disable weaopn model
			}
		}
		else
		{
			// only get viewangles from entity
			VectorCopy( ent->angles, pparams->cl_viewangles );
			pparams->cl_viewangles[PITCH] *= -3.0f;	// see CL_ProcessEntityUpdate()
		}
	}

	v_frametime = pparams->frametime;

	if( pparams->nextView == 0 )
	{
		// first renderer cycle, full screen
		switch( g_iUser1 )
		{
			case OBS_CHASE_LOCKED:
				V_GetChasePos( g_iUser2, NULL, v_origin, v_angles );
				break;
			case OBS_CHASE_FREE:
				V_GetChasePos( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;
			case OBS_ROAMING:
				VectorCopy( v_cl_angles, v_angles );
				VectorCopy( v_sim_org, v_origin );
				// override values if director is active
				gHUD.m_Spectator.GetDirectorCamera(v_origin, v_angles);
				break;
			case OBS_IN_EYE:
				V_CalcNormalRefdef( pparams );
				break;
			case OBS_MAP_FREE:
				pparams->onlyClientDraw = true;
				V_GetMapFreePosition( v_cl_angles, v_origin, v_angles );
				break;
			case OBS_MAP_CHASE:
				pparams->onlyClientDraw = true;
				V_GetMapChasePosition( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;
		}

		if( gHUD.m_Spectator.m_pip->value )
			pparams->nextView = 1;	// force a second renderer view

		gHUD.m_Spectator.m_iDrawCycle = 0;
	}
	else
	{
		// second renderer cycle, inset window
		// set inset parameters
		pparams->viewport[0] = XRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowX );	// change viewport to inset window
		pparams->viewport[1] = YRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowY );
		pparams->viewport[2] = XRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowWidth );
		pparams->viewport[3] = YRES_HD( gHUD.m_Spectator.m_OverviewData.insetWindowHeight );
		pparams->nextView = 0;	// on further view

		// override some settings in certain modes
		switch( (int)gHUD.m_Spectator.m_pip->value )
		{
			case INSET_CHASE_FREE:
				V_GetChasePos( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;	
			case INSET_IN_EYE:
				V_CalcNormalRefdef( pparams );
				break;
			case INSET_MAP_FREE:
				pparams->onlyClientDraw = true;
				V_GetMapFreePosition( v_cl_angles, v_origin, v_angles );
				break;
			case INSET_MAP_CHASE:
				pparams->onlyClientDraw = true;
				if( g_iUser1 == OBS_ROAMING )
					V_GetMapChasePosition( 0, v_cl_angles, v_origin, v_angles );
				else
					V_GetMapChasePosition( g_iUser2, v_cl_angles, v_origin, v_angles );
				break;
		}

		gHUD.m_Spectator.m_iDrawCycle = 1;
	}

	// write back new values into pparams
	VectorCopy( v_cl_angles, pparams->cl_viewangles );
	VectorCopy( v_angles, pparams->viewangles )
	VectorCopy( v_origin, pparams->vieworg );
}

void DLLEXPORT V_CalcRefdef( struct ref_params_s *pparams )
{
	// intermission / finale rendering
	if( pparams->intermission )
	{
		V_CalcIntermissionRefdef( pparams );	
	}
	else if( pparams->spectator || g_iUser1 )	// g_iUser true if in spectator mode
	{
		V_CalcSpectatorRefdef( pparams );	
	}
	else if( !pparams->paused )
	{
		V_CalcNormalRefdef( pparams );
	}

	RTEditor_OverrideView( pparams );
/*
// Example of how to overlay the whole screen with red at 50 % alpha
#define SF_TEST	1
#if SF_TEST
	{
		screenfade_t sf;
		gEngfuncs.pfnGetScreenFade( &sf );

		sf.fader = 255;
		sf.fadeg = 0;
		sf.fadeb = 0;
		sf.fadealpha = 128;
		sf.fadeFlags = FFADE_STAYOUT | FFADE_OUT;

		gEngfuncs.pfnSetScreenFade( &sf );
	}
#endif
*/
}

/*
=============
V_DropPunchAngle

=============
*/
void V_DropPunchAngle( float frametime, float *ev_punchangle )
{
	float len;

	len = VectorNormalize( ev_punchangle );
	// Smoothly ease back to neutral after weapon kick.
	len -= ( g_flRecoilReturnRate * V_GetPositiveCvarFloatByName( "cl_recoil_return_scale", 1.0f ) + len * 0.25f ) * (float)frametime;
	len = Q_max( len, 0.0f );
	VectorScale( ev_punchangle, len, ev_punchangle );
}

/*
=============
V_PunchAxis

Client side punch effect
=============
*/
void V_PunchAxis( int axis, float punch )
{
	g_ev_punchangle[axis] = punch;
	g_ev_recoilpending[axis] = 0.0f;
}

void V_GetWeaponRecoilAngles( float *angles )
{
	VectorCopy( g_ev_punchangle, angles );
}

/*
=============
V_Init
=============
*/
void V_Init( void )
{
	scr_ofsx = gEngfuncs.pfnRegisterVariable( "scr_ofsx","0", 0 );
	scr_ofsy = gEngfuncs.pfnRegisterVariable( "scr_ofsy","0", 0 );
	scr_ofsz = gEngfuncs.pfnRegisterVariable( "scr_ofsz","0", 0 );

	v_centermove = gEngfuncs.pfnRegisterVariable( "v_centermove", "0.15", 0 );
	v_centerspeed = gEngfuncs.pfnRegisterVariable( "v_centerspeed","500", 0 );

	cl_bobcycle = gEngfuncs.pfnRegisterVariable( "cl_bobcycle","0.8", 0 );// best default for my experimental gun wag (sjb)
	cl_bob = gEngfuncs.pfnRegisterVariable( "cl_bob","0.01", FCVAR_ARCHIVE );// best default for my experimental gun wag (sjb)
	cl_bobup = gEngfuncs.pfnRegisterVariable( "cl_bobup","0.5", 0 );
	cl_waterdist = gEngfuncs.pfnRegisterVariable( "cl_waterdist","4", 0 );
	cl_chasedist = gEngfuncs.pfnRegisterVariable( "cl_chasedist","112", 0 );
	cl_viewmodel_sway = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway","1", FCVAR_ARCHIVE );
	cl_viewmodel_sway_pos = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_pos","6", FCVAR_ARCHIVE );
	cl_viewmodel_sway_ang = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_ang","0", FCVAR_ARCHIVE );
	cl_viewmodel_sway_speed = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_speed","5", FCVAR_ARCHIVE );
	cl_viewmodel_sway_limit = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_limit","1.5", FCVAR_ARCHIVE );
	cl_viewmodel_sway_ads = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_ads","0.35", FCVAR_ARCHIVE );
	cl_viewmodel_sway_move = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_move","0.12", FCVAR_ARCHIVE );
	cl_viewmodel_sway_move_speed = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_move_speed","10", FCVAR_ARCHIVE );
	cl_viewmodel_sway_move_limit = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_move_limit","18", FCVAR_ARCHIVE );
	cl_recoil_enabled = gEngfuncs.pfnRegisterVariable( "cl_recoil_enabled", "1", FCVAR_ARCHIVE );
	cl_recoil_scale = gEngfuncs.pfnRegisterVariable( "cl_recoil_scale", "1", FCVAR_ARCHIVE );
	cl_recoil_attack_scale = gEngfuncs.pfnRegisterVariable( "cl_recoil_attack_scale", "1", FCVAR_ARCHIVE );
	cl_recoil_return_scale = gEngfuncs.pfnRegisterVariable( "cl_recoil_return_scale", "1", FCVAR_ARCHIVE );
	V_RegisterWeaponRecoilCvars();
	cl_melee_fx_enabled = gEngfuncs.pfnRegisterVariable( "cl_melee_fx_enabled", "1", FCVAR_ARCHIVE );
	cl_melee_recoil_scale = gEngfuncs.pfnRegisterVariable( "cl_melee_recoil_scale", "1", FCVAR_ARCHIVE );
	cl_melee_shake_scale = gEngfuncs.pfnRegisterVariable( "cl_melee_shake_scale", "1", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_pitch = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_pitch", "3", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_pitch_rand = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_pitch_rand", "0.15", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_yaw_min = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_yaw_min", "-0.12", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_yaw_max = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_yaw_max", "0.12", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_attack = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_attack", "0.1", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_return = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_return", "8", FCVAR_ARCHIVE );
	cl_melee_umbrella_miss_recoil_max = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_miss_recoil_max", "6", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_pitch = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_pitch", "10", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_pitch_rand = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_pitch_rand", "0.25", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_yaw_min = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_yaw_min", "-0.18", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_yaw_max = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_yaw_max", "0.18", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_attack = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_attack", "0.1", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_return = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_return", "7.5", FCVAR_ARCHIVE );
	cl_melee_shovel_recoil_max = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_recoil_max", "10", FCVAR_ARCHIVE );
	cl_melee_umbrella_hit_shake_amp = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_hit_shake_amp", "0.6", FCVAR_ARCHIVE );
	cl_melee_umbrella_hit_shake_freq = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_hit_shake_freq", "48", FCVAR_ARCHIVE );
	cl_melee_umbrella_hit_shake_duration = gEngfuncs.pfnRegisterVariable( "cl_melee_umbrella_hit_shake_duration", "0.14", FCVAR_ARCHIVE );
	cl_melee_shovel_secondary_shake_amp = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_secondary_shake_amp", "0.7", FCVAR_ARCHIVE );
	cl_melee_shovel_secondary_shake_freq = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_secondary_shake_freq", "44", FCVAR_ARCHIVE );
	cl_melee_shovel_secondary_shake_duration = gEngfuncs.pfnRegisterVariable( "cl_melee_shovel_secondary_shake_duration", "0.16", FCVAR_ARCHIVE );
}

//#define TRACE_TEST	1
#if TRACE_TEST

extern float in_fov;
/*
====================
CalcFov
====================
*/
float CalcFov( float fov_x, float width, float height )
{
	float a;
	float x;

	if( fov_x < 1.0f || fov_x > 179.0f )
		fov_x = 90.0f;	// error, set to 90

	x = width / tan( fov_x / 360.0f * M_PI_F );

	a = atan ( height / x );

	a = a * 360.0f / M_PI_F;

	return a;
}

int hitent = -1;

void V_Move( int mx, int my )
{
	float fov;
	float fx, fy;
	float dx, dy;
	float c_x, c_y;
	float dX, dY;
	vec3_t forward, up, right;
	vec3_t newangles;

	vec3_t farpoint;
	pmtrace_t tr;

	fov = CalcFov( in_fov, (float)ScreenWidth, (float)ScreenHeight );

	c_x = (float)ScreenWidth / 2.0f;
	c_y = (float)ScreenHeight / 2.0f;

	dx = (float)mx - c_x;
	dy = (float)my - c_y;

	// Proportion we moved in each direction
	fx = dx / c_x;
	fy = dy / c_y;

	dX = fx * in_fov / 2.0f;
	dY = fy * fov / 2.0f;

	newangles = v_angles;

	newangles[YAW] -= dX;
	newangles[PITCH] += dY;

	// Now rotate v_forward around that point
	AngleVectors( newangles, forward, right, up );

	farpoint = v_origin + 8192 * forward;

	// Trace
	tr = *( gEngfuncs.PM_TraceLine( (float *)&v_origin, (float *)&farpoint, PM_TRACELINE_PHYSENTSONLY, 2 /*point sized hull*/, -1 ) );

	if( tr.fraction != 1.0f && tr.ent != 0 )
	{
		hitent = PM_GetPhysEntInfo( tr.ent );
		PM_ParticleLine( (float *)&v_origin, (float *)&tr.endpos, 5, 1.0f, 0.0f );
	}
	else
	{
		hitent = -1;
	}
}
#endif
