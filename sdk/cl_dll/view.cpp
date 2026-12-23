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
#include "../game_shared/roster_scope_shared.h"
float HUD_GetFOV( void );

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
#include "../game_shared/weapon_recoil_shared.h"
#include "turret_hud.h"
#include "cinema.h"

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
#define SNIPER_ADS_HUD_EASE_RATE	8.0f
#define SCOPE_ENTRY_FADE_OUT_TIME	0.14f

float g_flSniperAdsBlend = 0.0f;
float g_flScopeEntryFade = 0.0f;
static float g_flScopeEntryFadeOutStart = -1.0f;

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
cvar_t	*cl_viewmodel_bob;
cvar_t	*cl_viewmodel_sway;
cvar_t	*cl_viewmodel_sway_pos;
cvar_t	*cl_viewmodel_sway_ang;
cvar_t	*cl_viewmodel_sway_speed;
cvar_t	*cl_viewmodel_sway_limit;
cvar_t	*cl_viewmodel_sway_move;
cvar_t	*cl_viewmodel_sway_move_speed;
cvar_t	*cl_viewmodel_sway_move_limit;
cvar_t	*cl_viewmodel_sway_ads;
cvar_t	*cl_viewmodel_sway_ads_limit;
cvar_t	*cl_viewmodel_sway_ads_angle_limit;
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

#define WEAPON_RECOIL_CVAR_NAME_LENGTH 64
#define WEAPON_RECOIL_CVAR_VALUE_LENGTH 16
#define WEAPON_RECOIL_CVAR_COUNT 6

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

	if( pparams->onground == -1 ||
		 pparams->time == lasttime )
	{
		// just use old value
		return bob;	
	}

	lasttime = pparams->time;

	bobtime += pparams->frametime;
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

	bob = sqrt( vel[0] * vel[0] + vel[1] * vel[1] ) * cl_bob->value;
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

// --- weapon poses -----------------------------------------------------------------
// The arsenal's firearms share one procedural aim pose (zoom comes from the server
// FOV) and one sprint pose; both are rotations about a pivot near the grip plus an
// offset, in view space, blended on top of every authored animation.

extern int g_iPlayerMoveFlags;
int CL_ButtonBits( int );
static inline void FxCross( const float *a, const float *b, float *out )
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}
float g_flWeaponAimBlend = 0.0f;   // 0 hip .. 1 aimed (eased), read by the crosshair
static float g_flWeaponAimLinear = 0.0f;
static float g_flWeaponSprintLinear = 0.0f;
// sprint weight follows a damped spring, so entering and leaving the run
// overshoots slightly like an authored transition
static float g_flWeaponSprintWeight = 0.0f;
static float g_flWeaponSprintVelocity = 0.0f;
static float g_flWeaponSprintPhase = 0.0f;
static cvar_t *cl_sprintbob[6];
static cvar_t *cl_sprintbob_stride;
static cvar_t *cl_sprintpose_damping;
static cvar_t *cl_aimpose_pivot_frac;
static cvar_t *cl_aimpose_pivot_reach;
static cvar_t *cl_sprintpose_freeze;

static cvar_t *cl_aimpose[6];      // x (forward) y (right) z (up) pitch yaw roll
static cvar_t *cl_aimpose_pivot[3];
static cvar_t *cl_aimpose_speed;
static cvar_t *cl_sprintpose[6];
static cvar_t *cl_sprintpose_speed;

static const char *const g_PoseWeapons[] = { "colt1902", "luger", "webley", "tommy", "winchester", "k43" };
// server aim FOV per weapon (weapon_arsenal.cpp), used when the pose is frozen
static const int g_PoseAimFov[] = { 70, 70, 70, 65, 70, 55 };
static cvar_t *cl_aimpose_freeze;
static cvar_t *cl_saw_exec_start[6];
static cvar_t *cl_saw_exec_end[6];
static cvar_t *cl_saw_exec_pivot[3];
static cvar_t *cl_saw_exec_in;
static cvar_t *cl_saw_exec_cut;
static cvar_t *cl_saw_exec_out;
static cvar_t *cl_saw_exec_vib;
static cvar_t *cl_saw_exec_preview;
static cvar_t *cl_saw_exec_style;
static cvar_t *cl_saw_exec_aim_z;
static float g_flSawExecStart = -10.0f;
static bool g_bSawExecPrev = false;
#define POSE_WEAPON_COUNT ( sizeof( g_PoseWeapons ) / sizeof( g_PoseWeapons[0] ))
static cvar_t *cl_aimpose_weapon[POSE_WEAPON_COUNT][3];

// index into g_PoseWeapons for "models/weapons/view/v_<name>.mdl", or -1
// melee weapons get the sprint pose (own settings, fixed pivot) but no aim pose;
// V_PoseWeaponIndex returns POSE_WEAPON_COUNT + their index
static const char *const g_PoseMelee[] = { "umbrella", "chainsaw", "knife", "knife_glass", "valvebat", "fireaxe", "pyramidaxe" };
#define POSE_MELEE_COUNT ( sizeof( g_PoseMelee ) / sizeof( g_PoseMelee[0] ))
static cvar_t *cl_sprintpose_melee[6];
static cvar_t *cl_sprintpose_melee_pivot[3];

static bool V_IsMeleePose( int w )
{
	return w >= (int)POSE_WEAPON_COUNT;
}

static int V_PoseWeaponIndex( const cl_entity_t *view )
{
	if( !view || !view->model )
		return -1;
	const char *name = strrchr( view->model->name, '/' );
	name = name ? name + 1 : view->model->name;
	if( strnicmp( name, "v_", 2 ))
		return -1;
	name += 2;
	for( int i = 0; i < (int)POSE_WEAPON_COUNT; ++i )
	{
		const size_t len = strlen( g_PoseWeapons[i] );
		if( !strnicmp( name, g_PoseWeapons[i], len ) && !stricmp( name + len, ".mdl" ))
			return i;
	}
	for( int i = 0; i < (int)POSE_MELEE_COUNT; ++i )
	{
		const size_t len = strlen( g_PoseMelee[i] );
		if( !strnicmp( name, g_PoseMelee[i], len ) && !stricmp( name + len, ".mdl" ))
			return (int)POSE_WEAPON_COUNT + i;
	}
	return -1;
}

static void V_RegisterWeaponPoseCvars( void )
{
	static const char *axes[6] = { "x", "y", "z", "pitch", "yaw", "roll" };
	// tuned against the converted pack models (see tools/viewmodels)
	static const char *aimDefaults[6] = { "-1", "-0.6", "-0.8", "3", "1.5", "-6" };
	static const char *sprintDefaults[6] = { "-1.5", "0.5", "-2.5", "-12", "10", "-20" };
	static char names[6 + 3 + 6 + POSE_WEAPON_COUNT * 3][48];
	int n = 0;
	for( int i = 0; i < 6; ++i, ++n )
	{
		snprintf( names[n], sizeof( names[n] ), "cl_aimpose_%s", axes[i] );
		cl_aimpose[i] = gEngfuncs.pfnRegisterVariable( names[n], (char *)aimDefaults[i], FCVAR_ARCHIVE );
	}
	// pivot: cl_aimpose_pivot_frac of the way from the viewmodel origin to the muzzle,
	// moved by cl_aimpose_pivot_x/y/z
	static const char *pivotDefaults[3] = { "0", "0", "0" };
	cl_aimpose_pivot_frac = gEngfuncs.pfnRegisterVariable( "cl_aimpose_pivot_frac", "0.6", FCVAR_ARCHIVE );
	cl_aimpose_pivot_reach = gEngfuncs.pfnRegisterVariable( "cl_aimpose_pivot_reach", "25", FCVAR_ARCHIVE );
	for( int i = 0; i < 3; ++i, ++n )
	{
		snprintf( names[n], sizeof( names[n] ), "cl_aimpose_pivot_%s", axes[i] );
		cl_aimpose_pivot[i] = gEngfuncs.pfnRegisterVariable( names[n], (char *)pivotDefaults[i], FCVAR_ARCHIVE );
	}
	for( int i = 0; i < 6; ++i, ++n )
	{
		snprintf( names[n], sizeof( names[n] ), "cl_sprintpose_%s", axes[i] );
		cl_sprintpose[i] = gEngfuncs.pfnRegisterVariable( names[n], (char *)sprintDefaults[i], FCVAR_ARCHIVE );
	}
	for( int w = 0; w < (int)POSE_WEAPON_COUNT; ++w )
	{
		for( int i = 0; i < 3; ++i, ++n )
		{
			snprintf( names[n], sizeof( names[n] ), "cl_aimpose_%s_%s", g_PoseWeapons[w], axes[i] );
			cl_aimpose_weapon[w][i] = gEngfuncs.pfnRegisterVariable( names[n], "0", FCVAR_ARCHIVE );
		}
	}
	cl_aimpose_speed = gEngfuncs.pfnRegisterVariable( "cl_aimpose_speed", "9", FCVAR_ARCHIVE );
	cl_sprintpose_speed = gEngfuncs.pfnRegisterVariable( "cl_sprintpose_speed", "11", FCVAR_ARCHIVE );
	cl_sprintpose_damping = gEngfuncs.pfnRegisterVariable( "cl_sprintpose_damping", "0.6", FCVAR_ARCHIVE );
	// melee hold differently from the guns: their own sprint pose and pivot
	static const char *meleeNames[6] = { "cl_sprintpose_melee_x", "cl_sprintpose_melee_y", "cl_sprintpose_melee_z",
		"cl_sprintpose_melee_pitch", "cl_sprintpose_melee_yaw", "cl_sprintpose_melee_roll" };
	static const char *meleeDefaults[6] = { "-1", "1", "-2", "-10", "8", "-15" };
	for( int i = 0; i < 6; ++i )
		cl_sprintpose_melee[i] = gEngfuncs.pfnRegisterVariable( meleeNames[i], (char *)meleeDefaults[i], FCVAR_ARCHIVE );
	static const char *meleePivotNames[3] = { "cl_sprintpose_melee_pivot_x", "cl_sprintpose_melee_pivot_y", "cl_sprintpose_melee_pivot_z" };
	static const char *meleePivotDefaults[3] = { "14", "4", "-6" };
	for( int i = 0; i < 3; ++i )
		cl_sprintpose_melee_pivot[i] = gEngfuncs.pfnRegisterVariable( meleePivotNames[i], (char *)meleePivotDefaults[i], FCVAR_ARCHIVE );
	// tuning aid: hold the sprint pose standing still (the cycle runs on a fixed pace)
	cl_sprintpose_freeze = gEngfuncs.pfnRegisterVariable( "cl_sprintpose_freeze", "0", 0 );
	// running cycle on top of the sprint pose, same axes as the pose
	static const char *sprintBobNames[6] = { "cl_sprintbob_x", "cl_sprintbob_y", "cl_sprintbob_z",
		"cl_sprintbob_pitch", "cl_sprintbob_yaw", "cl_sprintbob_roll" };
	static const char *sprintBobDefaults[6] = { "0.4", "1.1", "0.7", "2.5", "3.5", "5" };
	for( int i = 0; i < 6; ++i )
		cl_sprintbob[i] = gEngfuncs.pfnRegisterVariable( sprintBobNames[i], (char *)sprintBobDefaults[i], FCVAR_ARCHIVE );
	cl_sprintbob_stride = gEngfuncs.pfnRegisterVariable( "cl_sprintbob_stride", "220", FCVAR_ARCHIVE );
	// tuning aids: hold the aim pose and zoom; keep the weapon visible in developer mode
	cl_aimpose_freeze = gEngfuncs.pfnRegisterVariable( "cl_aimpose_freeze", "0", 0 );
	gEngfuncs.pfnRegisterVariable( "cl_devmode_viewmodel", "0", FCVAR_ARCHIVE );

	// DOOM-style chainsaw bisection execution viewmodel transform knobs
	static const char *sawStartNames[6] = { "cl_saw_exec_start_x", "cl_saw_exec_start_y", "cl_saw_exec_start_z",
		"cl_saw_exec_start_pitch", "cl_saw_exec_start_yaw", "cl_saw_exec_start_roll" };
	static const char *sawStartDefaults[6] = { "2.5", "5.5", "-2.5", "-4", "-18", "-78" };
	static const char *sawEndNames[6] = { "cl_saw_exec_end_x", "cl_saw_exec_end_y", "cl_saw_exec_end_z",
		"cl_saw_exec_end_pitch", "cl_saw_exec_end_yaw", "cl_saw_exec_end_roll" };
	static const char *sawEndDefaults[6] = { "4.0", "-7.5", "-3.0", "6", "26", "-84" };
	static const char *sawPivotNames[3] = { "cl_saw_exec_pivot_x", "cl_saw_exec_pivot_y", "cl_saw_exec_pivot_z" };
	static const char *sawPivotDefaults[3] = { "12", "0", "-4" };
	for( int i = 0; i < 6; ++i )
	{
		cl_saw_exec_start[i] = gEngfuncs.pfnRegisterVariable( sawStartNames[i], (char *)sawStartDefaults[i], FCVAR_ARCHIVE );
		cl_saw_exec_end[i] = gEngfuncs.pfnRegisterVariable( sawEndNames[i], (char *)sawEndDefaults[i], FCVAR_ARCHIVE );
	}
	for( int i = 0; i < 3; ++i )
		cl_saw_exec_pivot[i] = gEngfuncs.pfnRegisterVariable( sawPivotNames[i], (char *)sawPivotDefaults[i], FCVAR_ARCHIVE );
	cl_saw_exec_in = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_in", "0.16", FCVAR_ARCHIVE );
	cl_saw_exec_cut = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_cut", "0.52", FCVAR_ARCHIVE );
	cl_saw_exec_out = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_out", "0.24", FCVAR_ARCHIVE );
	cl_saw_exec_vib = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_vib", "0.45", FCVAR_ARCHIVE );
	cl_saw_exec_preview = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_preview", "0", 0 );
	cl_saw_exec_style = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_style", "1", FCVAR_ARCHIVE );
	cl_saw_exec_aim_z = gEngfuncs.pfnRegisterVariable( "cl_saw_exec_aim_z", "8", FCVAR_ARCHIVE );
}

// FOV to hold while cl_aimpose_freeze is set (0: not frozen)
int V_WeaponPoseFreezeFov( void )
{
	if( !cl_aimpose_freeze || cl_aimpose_freeze->value <= 0.0f )
		return 0;
	const int w = V_PoseWeaponIndex( gEngfuncs.GetViewModel() );
	return w >= 0 && !V_IsMeleePose( w ) ? g_PoseAimFov[w] : 0;
}

static float V_Smooth01( float t )
{
	t = V_ClampFloat( t, 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// Move the blends toward the server aim flag and the client sprint state.
static void V_UpdateWeaponPoseBlend( struct ref_params_s *pparams, cl_entity_t *view )
{
	// the refdef can be computed more than once per client frame; step once
	static float lastTime = -1.0f;
	if( pparams->time == lastTime )
		return;
	lastTime = pparams->time;
	const int poseIndex = V_PoseWeaponIndex( view );
	const bool hasPose = poseIndex >= 0 && pparams->health > 0 && !CL_IsThirdPerson();
	const bool aiming = hasPose && !V_IsMeleePose( poseIndex ) &&
		(( g_iPlayerMoveFlags & PM_PLAYER_AIMING ) || cl_aimpose_freeze->value > 0.0f );
	const float speed = sqrtf( pparams->simvel[0] * pparams->simvel[0] + pparams->simvel[1] * pparams->simvel[1] );
	// the server decides (stamina, speed threshold) and blocks attacks to match
	// (strong melee swings run inside a sprint and drop the pose while they play)
	const bool sprinting = hasPose && !aiming && ( g_iPlayerMoveFlags & PM_PLAYER_SPRINTING ) &&
		!( g_iPlayerMoveFlags & PM_PLAYER_STRONG_SWING );
	const float dt = V_ClampFloat( pparams->frametime, 0.0f, 0.1f );
	const float aimStep = dt * Q_max( 0.1f, cl_aimpose_speed->value );
	const float sprintStep = dt * Q_max( 0.1f, cl_sprintpose_speed->value );
	g_flWeaponAimLinear = V_ClampFloat( g_flWeaponAimLinear + ( aiming ? aimStep : -aimStep ), 0.0f, 1.0f );
	(void)sprintStep;
	const bool sprintFrozen = hasPose && !aiming && cl_sprintpose_freeze->value > 0.0f;
	g_flWeaponSprintLinear = ( sprinting || sprintFrozen ) ? 1.0f : 0.0f;
	{
		// damped spring toward the target; underdamped for a small settle
		const float omega = Q_max( 0.5f, cl_sprintpose_speed->value );
		const float zeta = V_ClampFloat( cl_sprintpose_damping->value, 0.05f, 2.0f );
		const int steps = 4;
		const float h = dt / steps;
		for( int k = 0; k < steps; ++k )
		{
			const float accel = omega * omega * ( g_flWeaponSprintLinear - g_flWeaponSprintWeight ) -
				2.0f * zeta * omega * g_flWeaponSprintVelocity;
			g_flWeaponSprintVelocity += accel * h;
			g_flWeaponSprintWeight += g_flWeaponSprintVelocity * h;
		}
		g_flWeaponSprintWeight = V_ClampFloat( g_flWeaponSprintWeight, -0.2f, 1.25f );
		// one full cycle is two steps; advance by distance so the cycle matches the feet
		const float stride = Q_max( 20.0f, cl_sprintbob_stride->value );
		const float paceSpeed = sprintFrozen ? 300.0f : speed;
		g_flWeaponSprintPhase = fmodf( g_flWeaponSprintPhase + dt * paceSpeed / stride * 2.0f * M_PI_F, 2.0f * M_PI_F );
	}
	if( !hasPose )
	{
		g_flWeaponAimLinear = g_flWeaponSprintLinear = 0.0f;
		g_flWeaponSprintWeight = g_flWeaponSprintVelocity = 0.0f;
	}
	g_flWeaponAimBlend = V_Smooth01( g_flWeaponAimLinear );
}

// rotate v about the unit axis k by degrees
// float pointers: vec3_t is the Vector class here, and by value it would rotate a copy
static void V_RotateAbout( float *v, const float *k, float degrees )
{
	const float a = degrees * ( M_PI_F / 180.0f );
	const float c = cosf( a ), s = sinf( a );
	vec3_t cross;
	FxCross( k, v, cross );
	const float d = DotProduct( k, v ) * ( 1.0f - c );
	for( int i = 0; i < 3; ++i )
		v[i] = v[i] * c + cross[i] * s + k[i] * d;
}

// Pose (x forward, y right, z up, pitch up, yaw left, roll clockwise) about the
// pivot, applied to the viewmodel in its own frame.
static void V_ApplyPose( cl_entity_t *view, const float pose[6], const vec3_t pivot, float weight )
{
	if( weight <= 0.0f )
		return;
	vec3_t f, r, u;
	const vec3_t studioAngles = { -view->angles[PITCH], view->angles[YAW], view->angles[ROLL] };
	AngleVectors( studioAngles, f, r, u );
	const vec3_t f0 = { f[0], f[1], f[2] }, r0 = { r[0], r[1], r[2] }, u0 = { u[0], u[1], u[2] };

	// pivot in world-relative space, then rotate the basis about the local axes
	vec3_t p;
	for( int i = 0; i < 3; ++i )
		p[i] = f0[i] * pivot[0] + r0[i] * pivot[1] + u0[i] * pivot[2];
	vec3_t pRot = { p[0], p[1], p[2] };
	const float pitch = pose[3] * weight, yaw = pose[4] * weight, roll = pose[5] * weight;
	vec3_t axis;
	VectorCopy( r0, axis );
	V_RotateAbout( f, axis, pitch ); V_RotateAbout( u, axis, pitch ); V_RotateAbout( pRot, axis, pitch );
	VectorCopy( u, axis );
	V_RotateAbout( f, axis, yaw ); V_RotateAbout( r, axis, yaw ); V_RotateAbout( pRot, axis, yaw );
	VectorCopy( f, axis );
	V_RotateAbout( r, axis, roll ); V_RotateAbout( u, axis, roll ); V_RotateAbout( pRot, axis, roll );
	FxCross( f, u, r ); // keep the basis orthonormal

	for( int i = 0; i < 3; ++i )
		view->origin[i] += ( p[i] - pRot[i] ) + weight * ( f0[i] * pose[0] + r0[i] * pose[1] + u0[i] * pose[2] );

	// back to studio angles (AngleVectors convention; viewmodel pitch is negated)
	const float studioPitch = asinf( V_ClampFloat( -f[2], -1.0f, 1.0f )) * ( 180.0f / M_PI_F );
	view->angles[PITCH] = -studioPitch;
	view->angles[YAW] = atan2f( f[1], f[0] ) * ( 180.0f / M_PI_F );
	view->angles[ROLL] = atan2f( -r[2], u[2] ) * ( 180.0f / M_PI_F );
}

// Muzzle in the gun's own frame (x forward, y right, z up from the viewmodel origin),
// recovered from last frame's rendered attachment and the pose that produced it.
// The poses pivot partway along it, so every gun turns about its grip area.
static float g_vecMuzzleLocal[3];
static bool g_bMuzzleLocalValid;
static const struct model_s *g_pMuzzleLocalModel;
static float g_vecPrevPoseRel[3], g_vecPrevPoseAngles[3];
static bool g_bPrevPoseValid;

static void V_UpdateMuzzleLocal( struct ref_params_s *pparams, cl_entity_t *view )
{
	if( view->model != g_pMuzzleLocalModel )
	{
		g_pMuzzleLocalModel = view->model;
		g_bMuzzleLocalValid = false;
	}
	if( !g_bPrevPoseValid )
		return;
	const float scale = gEngfuncs.pfnGetCvarFloat( "r_viewmodel_scale" );
	if( scale <= 0.01f )
		return;
	vec3_t rel;
	for( int i = 0; i < 3; ++i )
		rel[i] = ( view->attachment[0][i] - v_origin[i] ) / scale - g_vecPrevPoseRel[i];
	if( DotProduct( rel, rel ) < 1.0f || DotProduct( rel, rel ) > 120.0f * 120.0f )
		return;
	vec3_t f, r, u;
	const vec3_t studioAngles = { -g_vecPrevPoseAngles[PITCH], g_vecPrevPoseAngles[YAW], g_vecPrevPoseAngles[ROLL] };
	AngleVectors( studioAngles, f, r, u );
	const float local[3] = { DotProduct( rel, f ), DotProduct( rel, r ), DotProduct( rel, u ) };
	// slow follow: firing and reload animations must not drag the pivot around
	const float a = g_bMuzzleLocalValid ? 1.0f - expf( -3.0f * V_ClampFloat( pparams->frametime, 0.0f, 0.1f )) : 1.0f;
	for( int i = 0; i < 3; ++i )
		g_vecMuzzleLocal[i] += ( local[i] - g_vecMuzzleLocal[i] ) * a;
	g_bMuzzleLocalValid = true;
}

static void V_ApplyChainsawExecPose( struct ref_params_s *pparams, cl_entity_t *view )
{
	if( !view || !view->model || !view->model->name || CL_IsThirdPerson() )
		return;
	if( !strstr( view->model->name, "v_chainsaw" ))
	{
		g_bSawExecPrev = false;
		return;
	}

	const bool execNow = ( g_iPlayerMoveFlags & PM_PLAYER_CHAINSAW_EXEC ) != 0;
	if( execNow && !g_bSawExecPrev )
		g_flSawExecStart = pparams->time;
	g_bSawExecPrev = execNow;

	const int preview = cl_saw_exec_preview ? (int)cl_saw_exec_preview->value : 0;
	const int style = cl_saw_exec_style ? (int)cl_saw_exec_style->value : 1;
	const float tIn = style == 1 ? 0.265f : Q_max( 0.02f, cl_saw_exec_in ? cl_saw_exec_in->value : 0.16f );
	const float tCut = Q_max( 0.05f, cl_saw_exec_cut ? cl_saw_exec_cut->value : 0.52f );
	const float tOut = style == 1 ? 0.50f : Q_max( 0.02f, cl_saw_exec_out ? cl_saw_exec_out->value : 0.24f );
	const float total = tIn + tCut + tOut;

	// Style 1 (default): pure authored START (2x speed) -> LOOP -> END with zero procedural offsets
	if( style == 1 )
	{
		if( preview == 3 )
		{
			const float age = fmodf( pparams->time, total + 0.45f );
			if( age >= 0.0f && age < total )
			{
				if( age < tIn )
				{
					view->curstate.sequence = 3;
					view->curstate.animtime = pparams->time - age;
					view->curstate.framerate = 2.0f;
				}
				else if( age < tIn + tCut )
				{
					view->curstate.sequence = 4;
					view->curstate.animtime = pparams->time - ( age - tIn );
					view->curstate.framerate = 1.0f;
				}
				else
				{
					view->curstate.sequence = 5;
					view->curstate.animtime = pparams->time - ( age - tIn - tCut );
					view->curstate.framerate = 1.0f;
				}
			}
			else
			{
				view->curstate.framerate = 1.0f;
			}
		}
		else if( execNow && view->curstate.sequence == 3 && ( pparams->time - g_flSawExecStart ) < tIn + 0.05f )
		{
			view->curstate.framerate = 2.0f;
		}
		else
		{
			view->curstate.framerate = 1.0f;
		}
		return;
	}
	view->curstate.framerate = 1.0f;

	float weight = 0.0f;
	float sweep = 0.0f;
	float vibWeight = 0.0f;
	float extraPose[6] = { 0, 0, 0, 0, 0, 0 };

	if( preview == 1 )
	{
		view->curstate.sequence = 4; // CHAINSAW_ATTACK1_LOOP (matches end of IN)
		weight = 1.0f;
		sweep = 0.0f;
	}
	else if( preview == 2 )
	{
		view->curstate.sequence = 4; // CHAINSAW_ATTACK1_LOOP (matches end of CUT)
		weight = 1.0f;
		sweep = 1.0f;
	}
	else if( preview == 3 || execNow || ( pparams->time - g_flSawExecStart >= 0.0f && pparams->time - g_flSawExecStart < total ))
	{
		const float age = ( preview == 3 ) ? fmodf( pparams->time, total + 0.45f ) : ( pparams->time - g_flSawExecStart );
		if( age < 0.0f || age >= total )
			return;

		if( preview == 3 )
		{
			if( age < tIn )
			{
				view->curstate.sequence = 3; // CHAINSAW_ATTACK1_START
				view->curstate.animtime = pparams->time - age;
			}
			else if( age < tIn + tCut )
			{
				view->curstate.sequence = 4; // CHAINSAW_ATTACK1_LOOP
				view->curstate.animtime = pparams->time - ( age - tIn );
			}
			else
			{
				view->curstate.sequence = 5; // CHAINSAW_ATTACK1_END
				view->curstate.animtime = pparams->time - ( age - tIn - tCut );
			}
		}

		if( age < tIn )
		{
			// IN: authored ATTACK1_START plays while smoothly blending 0 -> start pose
			const float u = V_Smooth01( age / tIn );
			weight = u;
			sweep = 0.0f;
			vibWeight = 0.0f;
		}
		else if( age < tIn + tCut )
		{
			// CUT: authored ATTACK1_LOOP plays; starts slow against resistance and accelerates to end pose
			const float u = V_ClampFloat(( age - tIn ) / tCut, 0.0f, 1.0f );
			weight = 1.0f;
			sweep = powf( u, 2.2f );
			vibWeight = 0.55f + 0.45f * sinf( u * M_PI_F );
		}
		else
		{
			// OUT: authored ATTACK1_END plays; brief breakthrough push past end pose, then smooth ease back to 0
			const float u = V_ClampFloat(( age - tIn - tCut ) / tOut, 0.0f, 1.0f );
			const float peakSplit = 0.25f;
			if( u < peakSplit )
			{
				const float p = u / peakSplit;
				const float push = sinf( p * M_PI_F * 0.5f );
				weight = 1.0f;
				sweep = 1.0f + 0.18f * push;
				vibWeight = ( 1.0f - p ) * 0.25f;
			}
			else
			{
				const float r = ( u - peakSplit ) / ( 1.0f - peakSplit );
				weight = 1.0f - V_Smooth01( r );
				sweep = 1.18f;
				vibWeight = 0.0f;
			}
		}
	}
	else
	{
		return;
	}

	float pose[6];
	for( int i = 0; i < 6; ++i )
	{
		const float s = cl_saw_exec_start[i] ? cl_saw_exec_start[i]->value : 0.0f;
		const float e = cl_saw_exec_end[i] ? cl_saw_exec_end[i]->value : 0.0f;
		pose[i] = s + ( e - s ) * sweep + extraPose[i];
	}

	const float vib = ( cl_saw_exec_vib ? cl_saw_exec_vib->value : 0.45f ) * vibWeight;
	if( vib > 0.001f )
	{
		const float t = pparams->time;
		pose[0] += sinf( t * 95.0f ) * vib * 0.6f;
		pose[1] += cosf( t * 113.0f ) * vib * 0.7f;
		pose[2] += sinf( t * 131.0f ) * vib * 0.8f;
		pose[3] += cosf( t * 89.0f ) * vib * 2.2f;
		pose[5] += sinf( t * 107.0f ) * vib * 3.0f;
	}

	vec3_t pivot = {
		cl_saw_exec_pivot[0] ? cl_saw_exec_pivot[0]->value : 12.0f,
		cl_saw_exec_pivot[1] ? cl_saw_exec_pivot[1]->value : 0.0f,
		cl_saw_exec_pivot[2] ? cl_saw_exec_pivot[2]->value : -4.0f
	};
	V_ApplyPose( view, pose, pivot, weight );
}

static void V_ApplyWeaponPoses( struct ref_params_s *pparams, cl_entity_t *view )
{
	const int w = V_PoseWeaponIndex( view );
	if( w < 0 )
	{
		g_bPrevPoseValid = false;
		return;
	}
	const bool melee = V_IsMeleePose( w );
	V_UpdateMuzzleLocal( pparams, view );
	// guns: pivot partway to the muzzle, plus the tuning offset; melee: a fixed pivot
	const float frac = g_bMuzzleLocalValid && !melee ? V_ClampFloat( cl_aimpose_pivot_frac->value, 0.0f, 1.5f ) : 0.0f;
	// long barrels (K43) would push the pivot past the hands: cap the reach it is measured on
	const float reach = Q_max( 1.0f, cl_aimpose_pivot_reach->value );
	const float reachScale = g_vecMuzzleLocal[0] > reach ? reach / g_vecMuzzleLocal[0] : 1.0f;
	vec3_t pivot;
	for( int i = 0; i < 3; ++i )
		pivot[i] = g_vecMuzzleLocal[i] * reachScale * frac + ( melee ? cl_sprintpose_melee_pivot[i] : cl_aimpose_pivot[i] )->value;
	float aim[6], sprint[6];
	for( int i = 0; i < 6; ++i )
	{
		aim[i] = melee ? 0.0f : cl_aimpose[i]->value + ( i < 3 ? cl_aimpose_weapon[w][i]->value : 0.0f );
		sprint[i] = ( melee ? cl_sprintpose_melee[i] : cl_sprintpose[i] )->value;
	}
	// running cycle: sideways sway and roll once per stride, a dip and pitch nod per step
	const float ph = g_flWeaponSprintPhase;
	const float wave[6] = {
		cosf( 2.0f * ph ),                 // push forward on each footfall
		sinf( ph ),                        // weight shifts side to side
		-fabsf( sinf( ph )) * 2.0f + 1.0f, // dips at each footfall
		sinf( 2.0f * ph + 0.7f ),          // pitch nod trails the dip
		sinf( ph + 0.5f ),                 // yaw trails the sideways shift
		sinf( ph ) };                      // roll leans into the step
	const float bobWeight = V_ClampFloat( g_flWeaponSprintWeight, 0.0f, 1.0f );
	for( int i = 0; i < 6; ++i )
		sprint[i] += cl_sprintbob[i]->value * wave[i] * bobWeight;
	V_ApplyPose( view, sprint, pivot, g_flWeaponSprintWeight );
	V_ApplyPose( view, aim, pivot, g_flWeaponAimBlend );

	for( int i = 0; i < 3; ++i )
	{
		g_vecPrevPoseRel[i] = view->origin[i] - pparams->vieworg[i];
		g_vecPrevPoseAngles[i] = view->angles[i];
	}
	g_bPrevPoseValid = true;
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
		WEAPON_TAURUS,
		WEAPON_MP5,
		WEAPON_SHOTGUN,
		WEAPON_SNIPER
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

	if( !stricmp( pViewmodelName, "models/weapons/view/v_umbrella.mdl" ) )
		return 0.6f;

	return 1.0f;
}

static float V_GetViewModelBobPhase( double bobTime, float cycleDuration )
{
	cycleDuration = Q_max( cycleDuration, 0.1f );
	float cycle = (float)( bobTime - (int)( bobTime / cycleDuration ) * cycleDuration );
	cycle /= cycleDuration;

	const float flBobUp = V_ClampFloat( cl_bobup ? cl_bobup->value : 0.5f, 0.05f, 0.95f );
	if( cycle < flBobUp )
		return M_PI_F * cycle / flBobUp;

	return M_PI_F + M_PI_F * ( cycle - flBobUp ) / ( 1.0f - flBobUp );
}

// --- walking and camera motion -------------------------------------------------------
// One walk cycle (two steps) per cl_walkbob_stride units walked, so the bob matches the
// feet; the sprint cycle (g_flWeaponSprintPhase) takes over while running. The camera
// gets a small step dip, sway and nod, a lift on takeoff and a sprung dip on landing.
static cvar_t *cl_walkbob[6];
static cvar_t *cl_walkbob_stride;
static cvar_t *cl_cammotion, *cl_cambob_walk, *cl_cambob_sprint, *cl_camroll, *cl_camland, *cl_camjump, *cl_camair;
static float g_flWalkPhase = 0.0f;
static float g_flWalkWeight = 0.0f;
static float g_flCamZ = 0.0f, g_flCamZVel = 0.0f;
static float g_flCamPitch = 0.0f, g_flCamPitchVel = 0.0f;
static float g_flCamAirPitch = 0.0f, g_flGunAirLift = 0.0f;
static float g_flCamOffsetZ = 0.0f, g_flCamOffsetPitch = 0.0f, g_flCamOffsetRoll = 0.0f;

static void V_RegisterCameraMotionCvars( void )
{
	static const char *names[6] = { "cl_walkbob_x", "cl_walkbob_y", "cl_walkbob_z",
		"cl_walkbob_pitch", "cl_walkbob_yaw", "cl_walkbob_roll" };
	static const char *defaults[6] = { "0.12", "0.45", "0.3", "0.9", "1.0", "1.6" };
	for( int i = 0; i < 6; ++i )
		cl_walkbob[i] = gEngfuncs.pfnRegisterVariable( (char *)names[i], (char *)defaults[i], FCVAR_ARCHIVE );
	cl_walkbob_stride = gEngfuncs.pfnRegisterVariable( "cl_walkbob_stride", "150", FCVAR_ARCHIVE );
	cl_cammotion = gEngfuncs.pfnRegisterVariable( "cl_cammotion", "1", FCVAR_ARCHIVE );
	cl_cambob_walk = gEngfuncs.pfnRegisterVariable( "cl_cambob_walk", "0.8", FCVAR_ARCHIVE );
	cl_cambob_sprint = gEngfuncs.pfnRegisterVariable( "cl_cambob_sprint", "1.6", FCVAR_ARCHIVE );
	cl_camroll = gEngfuncs.pfnRegisterVariable( "cl_camroll", "1", FCVAR_ARCHIVE );
	cl_camland = gEngfuncs.pfnRegisterVariable( "cl_camland", "1", FCVAR_ARCHIVE );
	cl_camjump = gEngfuncs.pfnRegisterVariable( "cl_camjump", "1", FCVAR_ARCHIVE );
	cl_camair = gEngfuncs.pfnRegisterVariable( "cl_camair", "1", FCVAR_ARCHIVE );
}

static void V_UpdateCameraMotion( struct ref_params_s *pparams )
{
	static float lastTime = -1.0f;
	static bool wasOnGround = true;
	static float airVz = 0.0f;
	if( pparams->time == lastTime )
		return; // the refdef can run more than once a frame: step once
	lastTime = pparams->time;

	const float dt = V_ClampFloat( pparams->frametime, 0.0f, 0.1f );
	const bool active = cl_cammotion->value > 0.0f && pparams->health > 0 && !CL_IsThirdPerson() && pparams->waterlevel < 2;
	const bool onGround = pparams->onground != 0;
	const float speed = sqrtf( pparams->simvel[0] * pparams->simvel[0] + pparams->simvel[1] * pparams->simvel[1] );

	// walk envelope and cycle
	const float target = ( active && onGround ) ? V_ClampFloat( speed / 190.0f, 0.0f, 1.0f ) : 0.0f;
	const float rate = target > g_flWalkWeight ? 8.0f : 5.0f;
	g_flWalkWeight += ( target - g_flWalkWeight ) * ( 1.0f - expf( -rate * dt ));
	if( onGround )
		g_flWalkPhase = fmodf( g_flWalkPhase + dt * speed / Q_max( 20.0f, cl_walkbob_stride->value ) * 2.0f * M_PI_F, 2.0f * M_PI_F );

	// takeoff and landing kick the springs
	if( active )
	{
		if( onGround && !wasOnGround )
		{
			const float fall = -airVz;
			if( fall > 80.0f )
			{
				const float s = V_ClampFloat(( fall - 80.0f ) / 520.0f, 0.0f, 1.0f );
				const float k = Q_max( 0.0f, cl_camland->value );
				g_flCamZVel -= ( 30.0f + 110.0f * s ) * k;
				g_flCamPitchVel += ( 12.0f + 60.0f * s ) * k;
			}
		}
		else if( !onGround && wasOnGround && pparams->simvel[2] > 100.0f )
		{
			const float k = Q_max( 0.0f, cl_camjump->value );
			g_flCamZVel += 22.0f * k;
			g_flCamPitchVel -= 10.0f * k;
		}
	}
	if( !onGround )
		airVz = pparams->simvel[2];
	wasOnGround = onGround;

	// in the air the view tips up while rising and down while falling; the gun floats
	const float airTarget = ( active && !onGround ) ? V_ClampFloat( -pparams->simvel[2] * 0.0025f, -1.0f, 1.5f ) * cl_camair->value : 0.0f;
	const float gunTarget = ( active && !onGround ) ? V_ClampFloat( -pparams->simvel[2] * 0.004f, -1.0f, 1.5f ) * cl_camair->value : 0.0f;
	const float airK = 1.0f - expf( -6.0f * dt );
	g_flCamAirPitch += ( airTarget - g_flCamAirPitch ) * airK;
	g_flGunAirLift += ( gunTarget - g_flGunAirLift ) * airK;

	// damped springs back to rest
	{
		const float omega = 13.0f, zeta = 0.5f;
		const int steps = 4;
		const float h = dt / steps;
		for( int k = 0; k < steps; ++k )
		{
			g_flCamZVel += ( -omega * omega * g_flCamZ - 2.0f * zeta * omega * g_flCamZVel ) * h;
			g_flCamZ += g_flCamZVel * h;
			g_flCamPitchVel += ( -omega * omega * g_flCamPitch - 2.0f * zeta * omega * g_flCamPitchVel ) * h;
			g_flCamPitch += g_flCamPitchVel * h;
		}
		g_flCamZ = V_ClampFloat( g_flCamZ, -10.0f, 6.0f );
		g_flCamPitch = V_ClampFloat( g_flCamPitch, -4.0f, 6.0f );
	}
	if( !active )
	{
		g_flCamOffsetZ = g_flCamOffsetPitch = g_flCamOffsetRoll = 0.0f;
		g_flCamZ = g_flCamZVel = g_flCamPitch = g_flCamPitchVel = 0.0f;
		return;
	}

	// step dip (lowest at each footfall), sideways sway once a stride, a nod with the dip
	const float sprintW = V_ClampFloat( g_flWeaponSprintWeight, 0.0f, 1.0f ) * V_ClampFloat( g_flWalkWeight * 1.5f, 0.0f, 1.0f );
	const float walkW = g_flWalkWeight * ( 1.0f - sprintW );
	const float walkAmp = Q_max( 0.0f, cl_cambob_walk->value );
	const float sprintAmp = Q_max( 0.0f, cl_cambob_sprint->value );
	const float wp = g_flWalkPhase, sp = g_flWeaponSprintPhase;
	const float z = -0.5f * cosf( 2.0f * wp ) * walkAmp * walkW - 0.5f * cosf( 2.0f * sp ) * sprintAmp * sprintW;
	const float nod = 0.5f * cosf( 2.0f * wp + 0.4f ) * 0.35f * walkAmp * walkW + 0.5f * cosf( 2.0f * sp + 0.4f ) * 0.4f * sprintAmp * sprintW;
	const float roll = ( sinf( wp ) * 0.4f * walkAmp * walkW + sinf( sp ) * 0.5f * sprintAmp * sprintW ) * Q_max( 0.0f, cl_camroll->value );

	g_flCamOffsetZ = z + g_flCamZ;
	g_flCamOffsetPitch = nod + g_flCamPitch + g_flCamAirPitch;
	g_flCamOffsetRoll = roll;
}

// the gun's walking cycle on the same axes as the sprint bob (x forward, y right, z up)
static void V_AddViewModelStepSway( struct ref_params_s *pparams, cl_entity_t *view )
{
	if( !pparams || !view || !cl_viewmodel_bob || cl_viewmodel_bob->value <= 0.0f )
		return;
	const float weight = g_flWalkWeight * ( 1.0f - V_ClampFloat( g_flWeaponSprintWeight, 0.0f, 1.0f )) * cl_viewmodel_bob->value;
	if( weight > 0.0f )
	{
		const float ph = g_flWalkPhase;
		const float wave[6] = {
			cosf( 2.0f * ph ),                 // push forward on each footfall
			sinf( ph ),                        // weight shifts side to side
			-fabsf( sinf( ph )) * 2.0f + 1.0f, // dips at each footfall
			sinf( 2.0f * ph + 0.7f ),          // pitch nod trails the dip
			sinf( ph + 0.5f ),                 // yaw trails the sideways shift
			sinf( ph ) };                      // roll leans into the step
		float o[6];
		for( int i = 0; i < 6; ++i )
			o[i] = cl_walkbob[i]->value * wave[i] * weight;
		for( int i = 0; i < 3; ++i )
			view->origin[i] += pparams->forward[i] * o[0] + pparams->right[i] * o[1] + pparams->up[i] * o[2];
		view->angles[PITCH] -= o[3];
		view->angles[YAW] -= o[4];
		view->angles[ROLL] -= o[5];
	}
	// the gun lags the camera in the air and dips a little deeper on landing
	for( int i = 0; i < 3; ++i )
		view->origin[i] += pparams->up[i] * ( g_flGunAirLift + g_flCamZ * 0.4f );
}

static void V_AddViewModelSway( struct ref_params_s *pparams, cl_entity_t *view )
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
	const float flScale = V_GetViewModelSwayScale( view );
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
	g_flSniperAdsBlend = g_flScopeEntryFade = 0.0f;
	g_flScopeEntryFadeOutStart = -1.0f;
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
	bob = ( cl_cammotion && cl_cammotion->value > 0.0f ) ? 0.0f : V_CalcBob( pparams );

	// refresh position
	VectorCopy( pparams->simorg, pparams->vieworg );
	pparams->vieworg[2] += bob ;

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

	V_UpdateCameraMotion( pparams );
	pparams->vieworg[2] += g_flCamOffsetZ;
	pparams->viewangles[PITCH] += g_flCamOffsetPitch;
	pparams->viewangles[ROLL] += g_flCamOffsetRoll;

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

	// Use predicted origin as view origin.
	VectorCopy( pparams->simorg, view->origin );      
	view->origin[2] += waterOffset;
	VectorAdd( view->origin, pparams->viewheight, view->origin );

	// Match the camera's anti-node-plane bias so the viewmodel does not retain a
	// small world-space separation that changes its screen position with pitch.
	view->origin[0] += 1.0f / 32.0f;
	view->origin[1] += 1.0f / 32.0f;
	view->origin[2] += 1.0f / 32.0f;

	// Let the viewmodel shake at about 10% of the amplitude
	gEngfuncs.V_ApplyShake( view->origin, view->angles, 0.9f );

	// Keep the weapon aligned with the camera's vertical bob. Its visible walking
	// motion is added later as a dedicated multi-axis step sway.
	view->origin[2] += bob;
	view->origin[2] += g_flCamOffsetZ;
	view->angles[ROLL] += g_flCamOffsetRoll;

	// The K43 scope: the shared aim pose blends in, the view darkens over its
	// second half, and the scope overlay takes over once the pose has settled.
	V_UpdateWeaponPoseBlend( pparams, view );
	const char *pViewmodelName = ( view->model && view->model->name ) ? view->model->name : "";
	const bool k43 = !stricmp( pViewmodelName, "models/weapons/view/v_k43.mdl" );
	const bool wasScopeActive = g_flSniperAdsBlend > 0.0f;
	const bool aimingK43 = k43 && ( g_iPlayerMoveFlags & PM_PLAYER_AIMING ) && pparams->health > 0 && !CL_IsThirdPerson();
	RosterScopePresentation scope;
	scope.active = aimingK43 && g_flWeaponAimLinear >= 0.98f;
	scope.entryFade = aimingK43 ? V_Smooth01(( g_flWeaponAimLinear - 0.55f ) / 0.43f ) : 0.0f;
	g_flSniperAdsBlend = scope.active ? 1.0f : 0.0f;
	if( scope.active )
	{
		if( !wasScopeActive || g_flScopeEntryFadeOutStart < 0.0f )
			g_flScopeEntryFadeOutStart = pparams->time;
		float fadeProgress = ( pparams->time - g_flScopeEntryFadeOutStart ) / SCOPE_ENTRY_FADE_OUT_TIME;
		fadeProgress = Q_max( 0.0f, Q_min( fadeProgress, 1.0f ) );
		const float eased = fadeProgress * fadeProgress * ( 3.0f - 2.0f * fadeProgress );
		g_flScopeEntryFade = 1.0f - eased;
	}
	else
	{
		g_flScopeEntryFadeOutStart = -1.0f;
		g_flScopeEntryFade = scope.entryFade;
	}
	if( scope.active )
	{
		// Keep studio events alive (bolt sounds), but omit the visible mesh.
		// V_SetupViewModel restores kRenderNormal on the following frame.
		view->curstate.rendermode = kRenderTransTexture;
		view->curstate.renderamt = 0;
	}

	vec3_t motionOrigin, motionAngles;
	VectorCopy( view->origin, motionOrigin );
	VectorCopy( view->angles, motionAngles );
	V_AddViewModelStepSway( pparams, view );
	V_AddViewModelSway( pparams, view );

	// Limit the combined walking and turning sway after smoothing, so residual
	// hip-fire motion cannot exceed the ADS cap. Authored animations and recoil
	// are independent of this procedural offset.
	if( HUD_GetFOV() > 0.0f || V_WeaponPoseFreezeFov() > 0 )
	{
		const float scale = V_ClampFloat( cl_viewmodel_sway_ads->value, 0.0f, 1.0f );
		const float posLimit = Q_max( 0.0f, cl_viewmodel_sway_ads_limit->value );
		const float angLimit = Q_max( 0.0f, cl_viewmodel_sway_ads_angle_limit->value );
		vec3_t offset, rotation;
		for( int i = 0; i < 3; ++i )
		{
			offset[i] = ( view->origin[i] - motionOrigin[i] ) * scale;
			rotation[i] = ( view->angles[i] - motionAngles[i] ) * scale;
		}
		const float posLength = V_VectorLength( offset );
		const float angLength = V_VectorLength( rotation );
		const float posScale = posLength > posLimit ? posLimit / posLength : 1.0f;
		const float angScale = angLength > angLimit ? angLimit / angLength : 1.0f;
		for( int i = 0; i < 3; ++i )
		{
			view->origin[i] = motionOrigin[i] + offset[i] * posScale;
			view->angles[i] = motionAngles[i] + rotation[i] * angScale;
		}
	}

	// Preserve the legacy one-unit visual drop and view-size compensation in
	// camera-local vertical space. World-Z offsets drift on screen as pitch changes.
	float flViewModelUpOffset = -1.0f;
	if( pparams->viewsize == 110.0f )
	{
		flViewModelUpOffset += 1.0f;
	}
	else if( pparams->viewsize == 100.0f )
	{
		flViewModelUpOffset += 2.0f;
	}
	else if( pparams->viewsize == 90.0f )
	{
		flViewModelUpOffset += 1.0f;
	}
	else if( pparams->viewsize == 80.0f )
	{
		flViewModelUpOffset += 0.5f;
	}
	for( i = 0; i < 3; ++i )
		view->origin[i] += pparams->up[i] * flViewModelUpOffset;

	V_ApplyWeaponPoses( pparams, view );
	V_ApplyChainsawExecPose( pparams, view );

	// Add in the punchangle, if any
	VectorAdd( pparams->viewangles, pparams->punchangle, pparams->viewangles );

	// Include client side punch, too
	V_ApplyQueuedWeaponRecoil( pparams->frametime );
	VectorAdd( pparams->viewangles, (float *)&g_ev_punchangle, pparams->viewangles );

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

	// mounted gun: the eye sits behind it, so the first-person gun is where the world one was
	{
		vec3_t eye;
		const bool mounted = g_Turret.mounted;
		if( Turret_ViewOrigin( pparams->viewangles, pparams->vieworg, eye ))
		{
			vec3_t delta;
			VectorSubtract( eye, pparams->vieworg, delta );
			VectorCopy( eye, pparams->vieworg );
			if( mounted )
			{
				VectorCopy( eye, view->origin ); // no bob or sway on a mount
			}
			else
			{
				VectorAdd( view->origin, delta, view->origin );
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
		{ "models/weapons/player/p_crowbar.mdl",	"models/weapons/view/v_umbrella.mdl" },
		{ "models/weapons/world/w_chainsaw.mdl",	"models/weapons/view/v_chainsaw.mdl" },
		{ "models/weapons/player/p_9mmhandgun.mdl",	"models/weapons/view/v_colt1902.mdl" },
		{ "models/p_grenade.mdl",	"models/weapons/view/v_grenade.mdl" },
		{ "models/weapons/player/p_9mmar.mdl",		"models/weapons/view/v_tommy.mdl" },
		{ "models/weapons/player/p_shotgun.mdl",	"models/weapons/view/v_winchester.mdl" },
		{ "models/weapons/player/p_sniper.mdl",	"models/weapons/view/v_k43.mdl" },
		{ "models/weapons/player/p_taurus.mdl",	"models/weapons/view/v_webley.mdl" },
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
		Cinema_View( pparams );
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
	V_RegisterWeaponPoseCvars();
	V_RegisterCameraMotionCvars();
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
	cl_viewmodel_bob = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_bob","1", FCVAR_ARCHIVE );
	cl_viewmodel_sway = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway","1", FCVAR_ARCHIVE );
	cl_viewmodel_sway_pos = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_pos","6", FCVAR_ARCHIVE );
	cl_viewmodel_sway_ang = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_ang","0", FCVAR_ARCHIVE );
	cl_viewmodel_sway_speed = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_speed","5", FCVAR_ARCHIVE );
	cl_viewmodel_sway_limit = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_limit","1.5", FCVAR_ARCHIVE );
	cl_viewmodel_sway_move = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_move","0.12", FCVAR_ARCHIVE );
	cl_viewmodel_sway_move_speed = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_move_speed","10", FCVAR_ARCHIVE );
	cl_viewmodel_sway_move_limit = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_move_limit","18", FCVAR_ARCHIVE );
	// Retain the legacy bob-only setting; ADS motion now shares the sway controls.
	gEngfuncs.pfnRegisterVariable( "cl_viewmodel_bob_ads","0.35", FCVAR_ARCHIVE );
	cl_viewmodel_sway_ads = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_ads","0.35", FCVAR_ARCHIVE );
	cl_viewmodel_sway_ads_limit = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_ads_limit","0.35", FCVAR_ARCHIVE );
	cl_viewmodel_sway_ads_angle_limit = gEngfuncs.pfnRegisterVariable( "cl_viewmodel_sway_ads_angle_limit","0.5", FCVAR_ARCHIVE );
	cl_recoil_enabled = gEngfuncs.pfnRegisterVariable( "cl_recoil_enabled", "1", FCVAR_ARCHIVE );
	cl_recoil_scale = gEngfuncs.pfnRegisterVariable( "cl_recoil_scale", "1", FCVAR_ARCHIVE );
	cl_recoil_attack_scale = gEngfuncs.pfnRegisterVariable( "cl_recoil_attack_scale", "1", FCVAR_ARCHIVE );
	cl_recoil_return_scale = gEngfuncs.pfnRegisterVariable( "cl_recoil_return_scale", "1", FCVAR_ARCHIVE );
	V_RegisterWeaponRecoilCvars();
	// Compatibility-only no-ops: old user configs may still contain these names,
	// but the melee camera pivot and strike shake systems no longer exist.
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
