/*
gl_studio.c - studio model renderer
Copyright (C) 2010 Uncle Mike

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include <emmintrin.h>
#include "gl_local.h"
#include "xash3d_mathlib.h"
#include "const.h"
#include "r_studioint.h"
#include "triangleapi.h"
#include "customentity.h"
#include "studio.h"
#include "pm_local.h"
#include "pmtrace.h"
#include "viewmodel_scale.h"
#include "gl_ragdoll.h"
#include "ragdoll_physics.h"
#include "gl_skel.h"
#include "gl_still.h"
#include "gl_wounds.h"
#include "gl_distance.h"
#include "gl_fire.h"
#include "gl_liquid.h"

#define EVENT_CLIENT	5000	// less than this value it's a server-side studio events
#define MAX_LOCALLIGHTS	4

typedef struct
{
	char		name[MAX_OSPATH];
	char		modelname[MAX_OSPATH];
	model_t		*model;
} player_model_t;

// never gonna change, just shut up const warning
cvar_t r_shadows = { (char *)"r_shadows", (char *)"0", 0 };

static vec3_t hullcolor[8] =
{
{ 1.0f, 1.0f, 1.0f },
{ 1.0f, 0.5f, 0.5f },
{ 0.5f, 1.0f, 0.5f },
{ 1.0f, 1.0f, 0.5f },
{ 0.5f, 0.5f, 1.0f },
{ 1.0f, 0.5f, 1.0f },
{ 0.5f, 1.0f, 1.0f },
{ 1.0f, 1.0f, 1.0f },
};

typedef struct sortedmesh_s
{
	mstudiomesh_t	*mesh;
	int		flags;			// face flags
} sortedmesh_t;

typedef struct
{
	double		time;
	double		frametime;
	int		framecount;		// studio framecount
	qboolean		interpolate;
	int		rendermode;
	float		blend;			// blend value

	// bones
	matrix3x4		rotationmatrix;
	matrix3x4		bonestransform[MAXSTUDIOBONES];
	matrix3x4		lighttransform[MAXSTUDIOBONES];

	// boneweighting stuff
	matrix3x4		worldtransform[MAXSTUDIOBONES];

	// cached bones
	matrix3x4		cached_bonestransform[MAXSTUDIOBONES];
	matrix3x4		cached_lighttransform[MAXSTUDIOBONES];
	char		cached_bonenames[MAXSTUDIOBONES][32];
	int		cached_numbones;		// number of bones in cache

	sortedmesh_t	meshes[MAXSTUDIOMESHES];	// sorted meshes
	vec3_t		verts[MAXSTUDIOVERTS];
	vec3_t		norms[MAXSTUDIOVERTS];

	// lighting state
	float		ambientlight;
	float		shadelight;
	vec3_t		lightvec;			// averaging light direction
	vec3_t		lightspot;		// shadow spot
	vec3_t		lightcolor;		// averaging lightcolor
	vec3_t		blightvec[MAXSTUDIOBONES];	// bone light vecs
	vec3_t		lightvalues[MAXSTUDIOVERTS];	// precomputed lightvalues per each shared vertex of submodel

	// impact wounds of the model being drawn (world space), see gl_wounds.c
	wound_sphere_t	wounds[WOUND_MAX_SPHERES];
	int		numwounds;
	int		numpendingwounds;

	// chrome stuff
	vec3_t		chrome_origin;
	vec2_t		chrome[MAXSTUDIOVERTS];	// texture coords for surface normals
	vec3_t		chromeright[MAXSTUDIOBONES];	// chrome vector "right" in bone reference frames
	vec3_t		chromeup[MAXSTUDIOBONES];	// chrome vector "up" in bone reference frames
	int		chromeage[MAXSTUDIOBONES];	// last time chrome vectors were updated

	// glowshell stuff
	int		normaltable[MAXSTUDIOVERTS];	// glowshell uses this

	// elights cache
	int		numlocallights;
	int		lightage[MAXSTUDIOBONES];
	dlight_t		*locallight[MAX_LOCALLIGHTS];
	color24		locallightcolor[MAX_LOCALLIGHTS];
	vec4_t		lightpos[MAXSTUDIOVERTS][MAX_LOCALLIGHTS];
	vec3_t		lightbonepos[MAXSTUDIOBONES][MAX_LOCALLIGHTS];
	float		locallightR2[MAX_LOCALLIGHTS];

	// playermodels
	player_model_t  player_models[MAX_CLIENTS];

	// drawelements renderer
	vec3_t			arrayverts[MAXSTUDIOVERTS];
	vec2_t			arraycoord[MAXSTUDIOVERTS];
	unsigned short	arrayelems[MAXSTUDIOVERTS*6];
	GLubyte			arraycolor[MAXSTUDIOVERTS][4];
	uint			numverts;
	uint			numelems;
} studio_draw_state_t;

// studio-related cvars
static cvar_t			*r_studio_sort_textures;
static cvar_t			*cl_righthand = NULL;
static cvar_t			*r_viewmodel_arms = NULL; // first-person arms model merged onto view models
#if XASH_RAYTRACING
static cvar_t			*rt_viewmodel_reach = NULL;
static cvar_t			*r_viewmodel_scale = NULL; // published for client effects at the true muzzle
#endif
#if !XASH_RAYTRACING
static cvar_t* r_studio_drawelements;
#endif

static r_studio_interface_t	*pStudioDraw;
static studio_draw_state_t	g_studio;		// global studio state

// global variables
static qboolean		m_fDoRemap;
mstudiomodel_t		*m_pSubModel;
mstudiobodyparts_t		*m_pBodyPart;
player_info_t		*m_pPlayerInfo;
studiohdr_t		*m_pStudioHeader;
float			m_flGaitMovement;
int			g_iBackFaceCull;
int			g_nTopColor, g_nBottomColor;	// remap colors
int			g_nFaceFlags, g_nForceFaceFlags;

/*
====================
R_StudioInit

====================
*/
void R_StudioInit( void )
{
	r_studio_sort_textures = gEngfuncs.Cvar_Get( "r_studio_sort_textures", "0", FCVAR_GLCONFIG, "change draw order for additive meshes" );
#if !XASH_RAYTRACING
	r_studio_drawelements = gEngfuncs.Cvar_Get( "r_studio_drawelements", "1", FCVAR_GLCONFIG, "use glDrawElements for studiomodels" );
#endif

    Matrix3x4_LoadIdentity( g_studio.rotationmatrix );

	// g-cont. cvar disabled by Valve
//	gEngfuncs.Cvar_RegisterVariable( &r_shadows );
	r_skel_debug = gEngfuncs.Cvar_Get( "r_skel_debug", "0", 0, "show skeletons: 1 joints + 2 hitboxes + 4 attachments + 8 names" );

	g_studio.interpolate = true;
	g_studio.framecount = 0;
	m_fDoRemap = false;
}

/*
================
R_StudioSetupTimings

init current time for a given model
================
*/
static void R_StudioSetupTimings( void )
{
	if( RI.drawWorld )
	{
		// synchronize with server time
		g_studio.time = gpGlobals->time;
		g_studio.frametime = gpGlobals->time -   gpGlobals->oldtime;
	}
	else
	{
		// menu stuff
		g_studio.time = gpGlobals->realtime;
		g_studio.frametime = gpGlobals->frametime;
	}
}

/*
================
R_AllowFlipViewModel

should a flip the viewmodel if cl_righthand is set to 1
================
*/
static qboolean R_AllowFlipViewModel( cl_entity_t *e )
{
	if( cl_righthand && cl_righthand->value > 0 )
	{
		if( e == gEngfuncs.GetViewModel() )
			return true;
	}

	return false;
}

#if XASH_RAYTRACING
static float R_StudioViewmodelScale( void )
{
	if( !rt_viewmodel_reach || RI.currententity != gEngfuncs.GetViewModel() || !RI.currententity->model )
		return 1.0f;
	return SH_ViewmodelScaleForReach( RI.currententity->model->name, rt_viewmodel_reach->value );
}

static void R_StudioScaleViewmodelPoint( vec3_t point, float scale )
{
	int axis;
	// Scaling about the eye preserves every projection ray, including ADS.
	// Do not scale the bone matrices: lighting assumes orthonormal rotations.
	for( axis = 0; axis < 3; axis++ )
		point[axis] = RI.vieworg[axis] + scale * (point[axis] - RI.vieworg[axis]);
}
#endif

/*
================
R_StudioComputeBBox

Compute a full bounding box for current sequence
================
*/
static qboolean R_StudioComputeBBox( vec3_t bbox[8] )
{
	vec3_t		studio_mins, studio_maxs;
	vec3_t		mins, maxs, p1, p2;
	cl_entity_t	*e = RI.currententity;
	mstudioseqdesc_t	*pseqdesc;
	int		i;

	if( !m_pStudioHeader )
		return false;

	if( R_RagdollBounds( e, studio_mins, studio_maxs ))
	{
		if( bbox ) for( i = 0; i < 8; ++i )
		{
			bbox[i][0] = ( i & 1 ) ? studio_mins[0] : studio_maxs[0];
			bbox[i][1] = ( i & 2 ) ? studio_mins[1] : studio_maxs[1];
			bbox[i][2] = ( i & 4 ) ? studio_mins[2] : studio_maxs[2];
		}
		return bbox || !R_CullModel( e, studio_mins, studio_maxs );
	}

	// check if we have valid mins\maxs
	if( !VectorCompare( vec3_origin, RI.currentmodel->mins ))
	{
		// clipping bounding box
		VectorCopy( RI.currentmodel->mins, mins );
		VectorCopy( RI.currentmodel->maxs, maxs );
	}
	else
	{
		ClearBounds( mins, maxs );
	}

	// check sequence range
	if( e->curstate.sequence < 0 || e->curstate.sequence >= m_pStudioHeader->numseq )
		e->curstate.sequence = 0;

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + e->curstate.sequence;

	// add sequence box to the model box
	AddPointToBounds( pseqdesc->bbmin, mins, maxs );
	AddPointToBounds( pseqdesc->bbmax, mins, maxs );
	ClearBounds( studio_mins, studio_maxs );

	// compute a full bounding box
	for( i = 0; i < 8; i++ )
	{
  		p1[0] = ( i & 1 ) ? mins[0] : maxs[0];
  		p1[1] = ( i & 2 ) ? mins[1] : maxs[1];
  		p1[2] = ( i & 4 ) ? mins[2] : maxs[2];

		Matrix3x4_VectorTransform( g_studio.rotationmatrix, p1, p2 );
		AddPointToBounds( p2, studio_mins, studio_maxs );
		if( bbox ) VectorCopy( p2, bbox[i] );
	}

	if( !bbox && R_CullModel( e, studio_mins, studio_maxs ))
		return false; // model culled
	return true; // visible
}

void R_StudioComputeSkinMatrix( mstudioboneweight_t *boneweights, matrix3x4 result )
{
	float	flWeight0, flWeight1, flWeight2, flWeight3;
	int	i, numbones = 0;
	float	flTotal;

	for( i = 0; i < MAXSTUDIOBONEWEIGHTS; i++ )
	{
		if( boneweights->bone[i] != -1 )
			numbones++;
	}

	if( numbones == 4 )
	{
		vec4_t *boneMat0 = (vec4_t *)g_studio.worldtransform[boneweights->bone[0]];
		vec4_t *boneMat1 = (vec4_t *)g_studio.worldtransform[boneweights->bone[1]];
		vec4_t *boneMat2 = (vec4_t *)g_studio.worldtransform[boneweights->bone[2]];
		vec4_t *boneMat3 = (vec4_t *)g_studio.worldtransform[boneweights->bone[3]];
		flWeight0 = boneweights->weight[0] / 255.0f;
		flWeight1 = boneweights->weight[1] / 255.0f;
		flWeight2 = boneweights->weight[2] / 255.0f;
		flWeight3 = boneweights->weight[3] / 255.0f;
		flTotal = flWeight0 + flWeight1 + flWeight2 + flWeight3;

		if( flTotal < 1.0f ) flWeight0 += 1.0f - flTotal;	// compensate rounding error

		result[0][0] = boneMat0[0][0] * flWeight0 + boneMat1[0][0] * flWeight1 + boneMat2[0][0] * flWeight2 + boneMat3[0][0] * flWeight3;
		result[0][1] = boneMat0[0][1] * flWeight0 + boneMat1[0][1] * flWeight1 + boneMat2[0][1] * flWeight2 + boneMat3[0][1] * flWeight3;
		result[0][2] = boneMat0[0][2] * flWeight0 + boneMat1[0][2] * flWeight1 + boneMat2[0][2] * flWeight2 + boneMat3[0][2] * flWeight3;
		result[0][3] = boneMat0[0][3] * flWeight0 + boneMat1[0][3] * flWeight1 + boneMat2[0][3] * flWeight2 + boneMat3[0][3] * flWeight3;
		result[1][0] = boneMat0[1][0] * flWeight0 + boneMat1[1][0] * flWeight1 + boneMat2[1][0] * flWeight2 + boneMat3[1][0] * flWeight3;
		result[1][1] = boneMat0[1][1] * flWeight0 + boneMat1[1][1] * flWeight1 + boneMat2[1][1] * flWeight2 + boneMat3[1][1] * flWeight3;
		result[1][2] = boneMat0[1][2] * flWeight0 + boneMat1[1][2] * flWeight1 + boneMat2[1][2] * flWeight2 + boneMat3[1][2] * flWeight3;
		result[1][3] = boneMat0[1][3] * flWeight0 + boneMat1[1][3] * flWeight1 + boneMat2[1][3] * flWeight2 + boneMat3[1][3] * flWeight3;
		result[2][0] = boneMat0[2][0] * flWeight0 + boneMat1[2][0] * flWeight1 + boneMat2[2][0] * flWeight2 + boneMat3[2][0] * flWeight3;
		result[2][1] = boneMat0[2][1] * flWeight0 + boneMat1[2][1] * flWeight1 + boneMat2[2][1] * flWeight2 + boneMat3[2][1] * flWeight3;
		result[2][2] = boneMat0[2][2] * flWeight0 + boneMat1[2][2] * flWeight1 + boneMat2[2][2] * flWeight2 + boneMat3[2][2] * flWeight3;
		result[2][3] = boneMat0[2][3] * flWeight0 + boneMat1[2][3] * flWeight1 + boneMat2[2][3] * flWeight2 + boneMat3[2][3] * flWeight3;
	}
	else if( numbones == 3 )
	{
		vec4_t *boneMat0 = (vec4_t *)g_studio.worldtransform[boneweights->bone[0]];
		vec4_t *boneMat1 = (vec4_t *)g_studio.worldtransform[boneweights->bone[1]];
		vec4_t *boneMat2 = (vec4_t *)g_studio.worldtransform[boneweights->bone[2]];
		flWeight0 = boneweights->weight[0] / 255.0f;
		flWeight1 = boneweights->weight[1] / 255.0f;
		flWeight2 = boneweights->weight[2] / 255.0f;
		flTotal = flWeight0 + flWeight1 + flWeight2;

		if( flTotal < 1.0f ) flWeight0 += 1.0f - flTotal;	// compensate rounding error

		result[0][0] = boneMat0[0][0] * flWeight0 + boneMat1[0][0] * flWeight1 + boneMat2[0][0] * flWeight2;
		result[0][1] = boneMat0[0][1] * flWeight0 + boneMat1[0][1] * flWeight1 + boneMat2[0][1] * flWeight2;
		result[0][2] = boneMat0[0][2] * flWeight0 + boneMat1[0][2] * flWeight1 + boneMat2[0][2] * flWeight2;
		result[0][3] = boneMat0[0][3] * flWeight0 + boneMat1[0][3] * flWeight1 + boneMat2[0][3] * flWeight2;
		result[1][0] = boneMat0[1][0] * flWeight0 + boneMat1[1][0] * flWeight1 + boneMat2[1][0] * flWeight2;
		result[1][1] = boneMat0[1][1] * flWeight0 + boneMat1[1][1] * flWeight1 + boneMat2[1][1] * flWeight2;
		result[1][2] = boneMat0[1][2] * flWeight0 + boneMat1[1][2] * flWeight1 + boneMat2[1][2] * flWeight2;
		result[1][3] = boneMat0[1][3] * flWeight0 + boneMat1[1][3] * flWeight1 + boneMat2[1][3] * flWeight2;
		result[2][0] = boneMat0[2][0] * flWeight0 + boneMat1[2][0] * flWeight1 + boneMat2[2][0] * flWeight2;
		result[2][1] = boneMat0[2][1] * flWeight0 + boneMat1[2][1] * flWeight1 + boneMat2[2][1] * flWeight2;
		result[2][2] = boneMat0[2][2] * flWeight0 + boneMat1[2][2] * flWeight1 + boneMat2[2][2] * flWeight2;
		result[2][3] = boneMat0[2][3] * flWeight0 + boneMat1[2][3] * flWeight1 + boneMat2[2][3] * flWeight2;
	}
	else if( numbones == 2 )
	{
		vec4_t *boneMat0 = (vec4_t *)g_studio.worldtransform[boneweights->bone[0]];
		vec4_t *boneMat1 = (vec4_t *)g_studio.worldtransform[boneweights->bone[1]];
		flWeight0 = boneweights->weight[0] / 255.0f;
		flWeight1 = boneweights->weight[1] / 255.0f;
		flTotal = flWeight0 + flWeight1;

		if( flTotal < 1.0f ) flWeight0 += 1.0f - flTotal;	// compensate rounding error

		result[0][0] = boneMat0[0][0] * flWeight0 + boneMat1[0][0] * flWeight1;
		result[0][1] = boneMat0[0][1] * flWeight0 + boneMat1[0][1] * flWeight1;
		result[0][2] = boneMat0[0][2] * flWeight0 + boneMat1[0][2] * flWeight1;
		result[0][3] = boneMat0[0][3] * flWeight0 + boneMat1[0][3] * flWeight1;
		result[1][0] = boneMat0[1][0] * flWeight0 + boneMat1[1][0] * flWeight1;
		result[1][1] = boneMat0[1][1] * flWeight0 + boneMat1[1][1] * flWeight1;
		result[1][2] = boneMat0[1][2] * flWeight0 + boneMat1[1][2] * flWeight1;
		result[1][3] = boneMat0[1][3] * flWeight0 + boneMat1[1][3] * flWeight1;
		result[2][0] = boneMat0[2][0] * flWeight0 + boneMat1[2][0] * flWeight1;
		result[2][1] = boneMat0[2][1] * flWeight0 + boneMat1[2][1] * flWeight1;
		result[2][2] = boneMat0[2][2] * flWeight0 + boneMat1[2][2] * flWeight1;
		result[2][3] = boneMat0[2][3] * flWeight0 + boneMat1[2][3] * flWeight1;
	}
	else
	{
		Matrix3x4_Copy( result, g_studio.worldtransform[boneweights->bone[0]] );
	}
}

/*
===============
pfnGetCurrentEntity

===============
*/
static cl_entity_t *pfnGetCurrentEntity( void )
{
	return RI.currententity;
}

/*
===============
pfnPlayerInfo

===============
*/
player_info_t *pfnPlayerInfo( int index )
{
	if( !RI.drawWorld )
		index = -1;

	return gEngfuncs.pfnPlayerInfo( index );
}

/*
===============
pfnMod_ForName

===============
*/
static model_t *pfnMod_ForName( const char *model, int crash )
{
	return gEngfuncs.Mod_ForName( model, crash, false );
}

/*
===============
pfnGetPlayerState

===============
*/
entity_state_t *R_StudioGetPlayerState( int index )
{
	if( !RI.drawWorld )
		return &RI.currententity->curstate;

	return gEngfuncs.pfnGetPlayerState( index );
}

/*
===============
pfnGetViewEntity

===============
*/
static cl_entity_t *pfnGetViewEntity( void )
{
	return gEngfuncs.GetViewModel();
}

/*
===============
pfnGetEngineTimes

===============
*/
static void pfnGetEngineTimes( int *framecount, double *current, double *old )
{
	if( framecount ) *framecount = tr.realframecount;
	if( current ) *current = gpGlobals->time;
	if( old ) *old =   gpGlobals->oldtime;
}

/*
===============
pfnGetViewInfo

===============
*/
static void pfnGetViewInfo( float *origin, float *upv, float *rightv, float *forwardv )
{
	if( origin ) VectorCopy( RI.vieworg, origin );
	if( forwardv ) VectorCopy( RI.vforward, forwardv );
	if( rightv ) VectorCopy( RI.vright, rightv );
	if( upv ) VectorCopy( RI.vup, upv );
}

/*
===============
R_GetChromeSprite

===============
*/
static model_t *R_GetChromeSprite( void )
{
	return gEngfuncs.GetDefaultSprite( REF_CHROME_SPRITE );
}

/*
===============
pfnGetModelCounters

===============
*/
static void pfnGetModelCounters( int **s, int **a )
{
	*s = &g_studio.framecount;
	*a = &r_stats.c_studio_models_drawn;
}

/*
===============
pfnGetAliasScale

===============
*/
static void pfnGetAliasScale( float *x, float *y )
{
	if( x ) *x = 1.0f;
	if( y ) *y = 1.0f;
}

/*
===============
pfnStudioGetBoneTransform

===============
*/
static float ****pfnStudioGetBoneTransform( void )
{
	return (float ****)g_studio.bonestransform;
}

/*
===============
pfnStudioGetLightTransform

===============
*/
static float ****pfnStudioGetLightTransform( void )
{
	return (float ****)g_studio.lighttransform;
}

/*
===============
pfnStudioGetAliasTransform

===============
*/
static float ***pfnStudioGetAliasTransform( void )
{
	return NULL;
}

/*
===============
pfnStudioGetRotationMatrix

===============
*/
static float ***pfnStudioGetRotationMatrix( void )
{
	return (float ***)g_studio.rotationmatrix;
}

/*
====================
StudioPlayerBlend

====================
*/
void R_StudioPlayerBlend( mstudioseqdesc_t *pseqdesc, int *pBlend, float *pPitch )
{
	// calc up/down pointing
	*pBlend = (*pPitch * 3.0f);

	if( *pBlend < pseqdesc->blendstart[0] )
	{
		*pPitch -= pseqdesc->blendstart[0] / 3.0f;
		*pBlend = 0;
	}
	else if( *pBlend > pseqdesc->blendend[0] )
	{
		*pPitch -= pseqdesc->blendend[0] / 3.0f;
		*pBlend = 255;
	}
	else
	{
		if( pseqdesc->blendend[0] - pseqdesc->blendstart[0] < 0.1f ) // catch qc error
			*pBlend = 127;
		else *pBlend = 255 * (*pBlend - pseqdesc->blendstart[0]) / (pseqdesc->blendend[0] - pseqdesc->blendstart[0]);
		*pPitch = 0.0f;
	}
}

/*
====================
R_StudioLerpMovement

====================
*/
void R_StudioLerpMovement( cl_entity_t *e, double time, vec3_t origin, vec3_t angles )
{
	float	f = 1.0f;

	// don't do it if the goalstarttime hasn't updated in a while.
	// NOTE: Because we need to interpolate multiplayer characters, the interpolation time limit
	// was increased to 1.0 s., which is 2x the max lag we are accounting for.
	if( g_studio.interpolate && ( time < e->curstate.animtime + 1.0f ) && ( e->curstate.animtime != e->latched.prevanimtime ))
		f = ( time - e->curstate.animtime ) / ( e->curstate.animtime - e->latched.prevanimtime );

	// Con_Printf( "%4.2f %.2f %.2f\n", f, e->curstate.animtime, g_studio.time );
	VectorLerp( e->latched.prevorigin, f, e->curstate.origin, origin );

	if( !VectorCompareEpsilon( e->curstate.angles, e->latched.prevangles, ON_EPSILON ))
	{
		vec4_t	q, q1, q2;

		AngleQuaternion( e->curstate.angles, q1, false );
		AngleQuaternion( e->latched.prevangles, q2, false );
		QuaternionSlerp( q2, q1, f, q );
		QuaternionAngle( q, angles );
	}
	else VectorCopy( e->curstate.angles, angles );
}

/*
====================
StudioSetUpTransform

====================
*/
void R_StudioSetUpTransform( cl_entity_t *e )
{
	vec3_t	origin, angles;

	VectorCopy( e->origin, origin );
	VectorCopy( e->angles, angles );

	// interpolate monsters position (moved into UpdateEntityFields by user request)
	if( e->curstate.movetype == MOVETYPE_STEP && !FBitSet( ENGINE_GET_PARM( PARM_FEATURES ), ENGINE_COMPUTE_STUDIO_LERP ))
	{
		R_StudioLerpMovement( e, g_studio.time, origin, angles );
	}

	if( !FBitSet( ENGINE_GET_PARM( PARM_FEATURES ), ENGINE_COMPENSATE_QUAKE_BUG ))
		angles[PITCH] = -angles[PITCH]; // stupid quake bug

	// don't rotate clients, only aim
	if( e->player ) angles[PITCH] = 0.0f;

	Matrix3x4_CreateFromEntity( g_studio.rotationmatrix, angles, origin, 1.0f );

	if( tr.fFlipViewModel )
	{
		g_studio.rotationmatrix[0][1] = -g_studio.rotationmatrix[0][1];
		g_studio.rotationmatrix[1][1] = -g_studio.rotationmatrix[1][1];
		g_studio.rotationmatrix[2][1] = -g_studio.rotationmatrix[2][1];
	}
}

/*
====================
StudioEstimateFrame

====================
*/
float R_StudioEstimateFrame( cl_entity_t *e, mstudioseqdesc_t *pseqdesc )
{
	double	dfdt, f;

	if( g_studio.interpolate )
	{
		if( g_studio.time < e->curstate.animtime ) dfdt = 0.0;
		else dfdt = (g_studio.time - e->curstate.animtime) * e->curstate.framerate * pseqdesc->fps;
	}
	else dfdt = 0;

	if( pseqdesc->numframes <= 1 ) f = 0.0;
	else f = (e->curstate.frame * (pseqdesc->numframes - 1)) / 256.0f;

	f += dfdt;

	if( pseqdesc->flags & STUDIO_LOOPING )
	{
		if( pseqdesc->numframes > 1 )
			f -= (int)(f / (pseqdesc->numframes - 1)) *  (pseqdesc->numframes - 1);
		if( f < 0 ) f += (pseqdesc->numframes - 1);
	}
	else
	{
		if( f >= pseqdesc->numframes - 1.001 )
			f = pseqdesc->numframes - 1.001;
		if( f < 0.0 )  f = 0.0;
	}
	return f;
}

/*
====================
StudioEstimateInterpolant

====================
*/
float R_StudioEstimateInterpolant( cl_entity_t *e )
{
	float	dadt = 1.0f;

	if( g_studio.interpolate && ( e->curstate.animtime >= e->latched.prevanimtime + 0.01f ))
	{
		dadt = ( g_studio.time - e->curstate.animtime ) / 0.1f;
		if( dadt > 2.0f ) dadt = 2.0f;
	}

	return dadt;
}

/*
====================
CL_GetSequenceDuration

====================
*/
float CL_GetSequenceDuration( cl_entity_t *ent, int sequence )
{
	studiohdr_t	*pstudiohdr;
	mstudioseqdesc_t	*pseqdesc;

	if( ent->model != NULL && ent->model->type == mod_studio )
	{
		pstudiohdr = (studiohdr_t *)gEngfuncs.Mod_Extradata( mod_studio, ent->model );

		if( pstudiohdr )
		{
			sequence = bound( 0, sequence, pstudiohdr->numseq - 1 );
			pseqdesc = (mstudioseqdesc_t *)((byte *)pstudiohdr + pstudiohdr->seqindex) + sequence;

			if( pseqdesc->numframes > 1 && pseqdesc->fps > 0 )
				return (float)pseqdesc->numframes / (float)pseqdesc->fps;
		}
	}

	return 0.1f;
}


/*
====================
StudioFxTransform

====================
*/
void R_StudioFxTransform( cl_entity_t *ent, matrix3x4 transform )
{
	switch( ent->curstate.renderfx )
	{
	case kRenderFxDistort:
	case kRenderFxHologram:
		if( !gEngfuncs.COM_RandomLong( 0, 49 ))
		{
			int	axis = gEngfuncs.COM_RandomLong( 0, 1 );

			if( axis == 1 ) axis = 2; // choose between x & z
			VectorScale( transform[axis], gEngfuncs.COM_RandomFloat( 1.0f, 1.484f ), transform[axis] );
		}
		else if( !gEngfuncs.COM_RandomLong( 0, 49 ))
		{
			float	offset;
			int	axis = gEngfuncs.COM_RandomLong( 0, 1 );

			if( axis == 1 ) axis = 2; // choose between x & z
			offset = gEngfuncs.COM_RandomFloat( -10.0f, 10.0f );
			transform[gEngfuncs.COM_RandomLong( 0, 2 )][3] += offset;
		}
		break;
	case kRenderFxExplode:
		{
			float	scale;

			scale = 1.0f + ( g_studio.time - ent->curstate.animtime ) * 10.0f;
			if( scale > 2.0f ) scale = 2.0f; // don't blow up more than 200%

			transform[0][1] *= scale;
			transform[1][1] *= scale;
			transform[2][1] *= scale;
		}
		break;
	}
}

/*
====================
StudioCalcBoneAdj

====================
*/
void R_StudioCalcBoneAdj( float dadt, float *adj, const byte *pcontroller1, const byte *pcontroller2, byte mouthopen )
{
	mstudiobonecontroller_t	*pbonecontroller;
	float			value = 0.0f;
	int			i, j;

	pbonecontroller = (mstudiobonecontroller_t *)((byte *)m_pStudioHeader + m_pStudioHeader->bonecontrollerindex);

	for( j = 0; j < m_pStudioHeader->numbonecontrollers; j++ )
	{
		i = pbonecontroller[j].index;

		if( i == STUDIO_MOUTH )
		{
			// mouth hardcoded at controller 4
			value = (float)mouthopen / 64.0f;
			value = bound( 0.0f, value, 1.0f );
			value = (1.0f - value) * pbonecontroller[j].start + value * pbonecontroller[j].end;
		}
		else if( i < 4 )
		{
			// check for 360% wrapping
			if( FBitSet( pbonecontroller[j].type, STUDIO_RLOOP ))
			{
				if( abs( pcontroller1[i] - pcontroller2[i] ) > 128 )
				{
					int a = (pcontroller1[i] + 128) % 256;
					int b = (pcontroller2[i] + 128) % 256;
					value = (( a * dadt ) + ( b * ( 1.0f - dadt )) - 128) * (360.0f / 256.0f) + pbonecontroller[j].start;
				}
				else
				{
					value = ((pcontroller1[i] * dadt + (pcontroller2[i]) * (1.0f - dadt))) * (360.0f / 256.0f) + pbonecontroller[j].start;
				}
			}
			else
			{
				value = (pcontroller1[i] * dadt + pcontroller2[i] * (1.0f - dadt)) / 255.0f;
				value = bound( 0.0f, value, 1.0f );
				value = (1.0f - value) * pbonecontroller[j].start + value * pbonecontroller[j].end;
			}
		}

		switch( pbonecontroller[j].type & STUDIO_TYPES )
		{
		case STUDIO_XR:
		case STUDIO_YR:
		case STUDIO_ZR:
			adj[j] = DEG2RAD( value );
			break;
		case STUDIO_X:
		case STUDIO_Y:
		case STUDIO_Z:
			adj[j] = value;
			break;
		}
	}
}

/*
====================
StudioCalcRotations

====================
*/
void R_StudioCalcRotations( cl_entity_t *e, float pos[][3], vec4_t *q, mstudioseqdesc_t *pseqdesc, mstudioanim_t *panim, float f )
{
	int		i, frame;
	float		adj[MAXSTUDIOCONTROLLERS];
	float		s, dadt;
	mstudiobone_t	*pbone;

	// bah, fix this bug with changing sequences too fast
	if( f > pseqdesc->numframes - 1 )
	{
		f = 0.0f;
	}
	else if( f < -0.01f )
	{
		// BUG ( somewhere else ) but this code should validate this data.
		// This could cause a crash if the frame # is negative, so we'll go ahead
		// and clamp it here
		f = -0.01f;
	}

	frame = (int)f;

	dadt = R_StudioEstimateInterpolant( e );
	s = (f - frame);

	// add in programtic controllers
	pbone = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);

	R_StudioCalcBoneAdj( dadt, adj, e->curstate.controller, e->latched.prevcontroller, e->mouth.mouthopen );

	for( i = 0; i < m_pStudioHeader->numbones; i++, pbone++, panim++ )
	{
		gEngfuncs.R_StudioCalcBoneQuaternion( frame, s, pbone, panim, adj, q[i] );
		gEngfuncs.R_StudioCalcBonePosition( frame, s, pbone, panim, adj, pos[i] );
	}

	if( pseqdesc->motiontype & STUDIO_X ) pos[pseqdesc->motionbone][0] = 0.0f;
	if( pseqdesc->motiontype & STUDIO_Y ) pos[pseqdesc->motionbone][1] = 0.0f;
	if( pseqdesc->motiontype & STUDIO_Z ) pos[pseqdesc->motionbone][2] = 0.0f;
}

/*
====================
StudioSamplePose

Parent-relative pose of a sequence, controllers included. The only part of the
bone setup that depends on the model format. blend is 0..1 for both blending
values, or NULL to use the first blend only.
====================
*/
static void R_StudioSamplePose( cl_entity_t *e, model_t *mod, int sequence, float f, const float *blend, float pos[][3], vec4_t *q )
{
	mstudioseqdesc_t	*pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + sequence;
	mstudioanim_t	*panim;
	static vec3_t	pos2[MAXSTUDIOBONES];
	static vec4_t	q2[MAXSTUDIOBONES];
	static vec3_t	pos3[MAXSTUDIOBONES];
	static vec4_t	q3[MAXSTUDIOBONES];
	static vec3_t	pos4[MAXSTUDIOBONES];
	static vec4_t	q4[MAXSTUDIOBONES];

	if( Skel_FromStudio( m_pStudioHeader ))
	{
		static const float	first[2] = { 0.0f, 0.0f };
		float		adj[MAXSTUDIOCONTROLLERS] = { 0.0f };

		R_StudioCalcBoneAdj( R_StudioEstimateInterpolant( e ), adj, e->curstate.controller, e->latched.prevcontroller, e->mouth.mouthopen );
		Skel_SampleSequence( m_pStudioHeader, sequence, f, blend ? blend : first, pos, q );
		Skel_AdjustPose( m_pStudioHeader, adj, pos, q );
		return;
	}

	panim = gEngfuncs.R_StudioGetAnim( m_pStudioHeader, mod, pseqdesc );
	R_StudioCalcRotations( e, pos, q, pseqdesc, panim, f );

	if( !blend || pseqdesc->numblends <= 1 )
		return;

	panim += m_pStudioHeader->numbones;
	R_StudioCalcRotations( e, pos2, q2, pseqdesc, panim, f );
	gEngfuncs.R_StudioSlerpBones( m_pStudioHeader->numbones, q, pos, q2, pos2, blend[0] );

	if( pseqdesc->numblends == 4 )
	{
		panim += m_pStudioHeader->numbones;
		R_StudioCalcRotations( e, pos3, q3, pseqdesc, panim, f );

		panim += m_pStudioHeader->numbones;
		R_StudioCalcRotations( e, pos4, q4, pseqdesc, panim, f );

		gEngfuncs.R_StudioSlerpBones( m_pStudioHeader->numbones, q3, pos3, q4, pos4, blend[0] );
		gEngfuncs.R_StudioSlerpBones( m_pStudioHeader->numbones, q, pos, q3, pos3, blend[1] );
	}
}

/*
====================
StudioMergeBones

====================
*/
void R_StudioMergeBones( cl_entity_t *e, model_t *m_pSubModel )
{
	int		i, j;
	mstudiobone_t	*pbones;
	mstudioseqdesc_t	*pseqdesc;
	matrix3x4		bonematrix;
	static vec4_t	q[MAXSTUDIOBONES];
	static float	pos[MAXSTUDIOBONES][3];
	float		f;

	if( e->curstate.sequence >=  m_pStudioHeader->numseq )
		e->curstate.sequence = 0;

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + e->curstate.sequence;

	f = R_StudioEstimateFrame( e, pseqdesc );

	R_StudioSamplePose( e, m_pSubModel, e->curstate.sequence, f, NULL, pos, q );
	pbones = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);

	for( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		for( j = 0; j < g_studio.cached_numbones; j++ )
		{
			if( !Q_stricmp( pbones[i].name, g_studio.cached_bonenames[j] ))
			{
				Matrix3x4_Copy( g_studio.bonestransform[i], g_studio.cached_bonestransform[j] );
				Matrix3x4_Copy( g_studio.lighttransform[i], g_studio.cached_lighttransform[j] );
				break;
			}
		}

		if( j >= g_studio.cached_numbones )
		{
			Matrix3x4_FromOriginQuat( bonematrix, q[i], pos[i] );
			if( pbones[i].parent == -1 )
			{
				Matrix3x4_ConcatTransforms( g_studio.bonestransform[i], g_studio.rotationmatrix, bonematrix );
				Matrix3x4_Copy( g_studio.lighttransform[i], g_studio.bonestransform[i] );

				// apply client-side effects to the transformation matrix
				R_StudioFxTransform( e, g_studio.bonestransform[i] );
			}
			else
			{
				Matrix3x4_ConcatTransforms( g_studio.bonestransform[i], g_studio.bonestransform[pbones[i].parent], bonematrix );
				Matrix3x4_ConcatTransforms( g_studio.lighttransform[i], g_studio.lighttransform[pbones[i].parent], bonematrix );
			}
		}
	}
}

/*
====================
StudioSetupBones

====================
*/
static void R_StudioSetupBonesInner( cl_entity_t *e );
void R_StudioSetupBones( cl_entity_t *e )
{
	PROF_BEGIN( bonesStart );
	R_StudioSetupBonesInner( e );
	PROF_END( PROF_BONES, bonesStart );
}

static void R_StudioSetupBonesInner( cl_entity_t *e )
{
	float		f, dadt;
	vec2_t		blend;
	mstudiobone_t	*pbones;
	mstudioseqdesc_t	*pseqdesc;
	matrix3x4		bonematrix;
	static vec3_t	pos[MAXSTUDIOBONES];
	static vec4_t	q[MAXSTUDIOBONES];
	static vec3_t	pos2[MAXSTUDIOBONES];
	static vec4_t	q2[MAXSTUDIOBONES];
	const qboolean	skel = Skel_FromStudio( m_pStudioHeader ) != NULL;
	const qboolean	debug = r_skel_debug->value != 0.0f;
	static vec3_t	tracedpos[MAXSTUDIOBONES];
	static vec4_t	tracedq[MAXSTUDIOBONES];
	static matrix3x4	traced[MAXSTUDIOBONES];
	int		i;

	if( e->curstate.sequence >= m_pStudioHeader->numseq )
		e->curstate.sequence = 0;

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + e->curstate.sequence;

	f = R_StudioEstimateFrame( e, pseqdesc );

	dadt = R_StudioEstimateInterpolant( e );
	for( i = 0; i < 2; i++ )
		blend[i] = ( e->curstate.blending[i] * dadt + e->latched.prevblending[i] * ( 1.0f - dadt )) / 255.0f;
	R_StudioSamplePose( e, RI.currentmodel, e->curstate.sequence, f, blend, pos, q );
	if( debug )
	{
		memcpy( tracedpos, pos, m_pStudioHeader->numbones * sizeof( pos[0] ));
		memcpy( tracedq, q, m_pStudioHeader->numbones * sizeof( q[0] ));
	}

	if( skel )
	{
		// fades and layers
		R_SkelAnimate( e, RI.currentmodel, m_pStudioHeader, f, g_studio.time, pos, q );
		e->latched.prevframe = f;
	}
	else if( g_studio.interpolate && e->latched.sequencetime && ( e->latched.sequencetime + 0.2f > g_studio.time ) && ( e->latched.prevsequence < m_pStudioHeader->numseq ))
	{
		// blend from last sequence, clip prevframe
		for( i = 0; i < 2; i++ )
			blend[i] = e->latched.prevseqblending[i] / 255.0f;
		R_StudioSamplePose( e, RI.currentmodel, e->latched.prevsequence, e->latched.prevframe, blend, pos2, q2 );
		gEngfuncs.R_StudioSlerpBones( m_pStudioHeader->numbones, q, pos, q2, pos2, 1.0f - ( g_studio.time - e->latched.sequencetime ) / 0.2f );
	}
	else
	{
		// store prevframe otherwise
		e->latched.prevframe = f;
	}

	pbones = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);

	// calc gait animation
	if( m_pPlayerInfo && m_pPlayerInfo->gaitsequence != 0 )
	{
		qboolean	copy_bones = true;

		if( m_pPlayerInfo->gaitsequence >= m_pStudioHeader->numseq )
			m_pPlayerInfo->gaitsequence = 0;

		R_StudioSamplePose( e, RI.currentmodel, m_pPlayerInfo->gaitsequence, m_pPlayerInfo->gaitframe, NULL, pos2, q2 );

		for( i = 0; i < m_pStudioHeader->numbones; i++ )
		{
			if( !Q_strcmp( pbones[i].name, "Bip01 Spine" ))
				copy_bones = false;
			else if( !Q_strcmp( pbones[pbones[i].parent].name, "Bip01 Pelvis" ))
				copy_bones = true;

			if( !copy_bones ) continue;

			VectorCopy( pos2[i], pos[i] );
			Vector4Copy( q2[i], q[i] );
		}
	}

	for( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		Matrix3x4_FromOriginQuat( bonematrix, q[i], pos[i] );

		if( pbones[i].parent == -1 )
		{
			Matrix3x4_ConcatTransforms( g_studio.bonestransform[i], g_studio.rotationmatrix, bonematrix );
			Matrix3x4_Copy( g_studio.lighttransform[i], g_studio.bonestransform[i] );

			// apply client-side effects to the transformation matrix
			R_StudioFxTransform( e, g_studio.bonestransform[i] );
		}
		else
		{
			Matrix3x4_ConcatTransforms( g_studio.bonestransform[i], g_studio.bonestransform[pbones[i].parent], bonematrix );
			Matrix3x4_ConcatTransforms( g_studio.lighttransform[i], g_studio.lighttransform[pbones[i].parent], bonematrix );
		}

		if( skel )
		{
			R_SkelSpring( e, m_pStudioHeader, i, g_studio.bonestransform[i] );
			Matrix3x4_Copy( g_studio.lighttransform[i], g_studio.bonestransform[i] );
		}
	}

	for( i = 0; debug && i < m_pStudioHeader->numbones; i++ )
	{
		Matrix3x4_FromOriginQuat( bonematrix, tracedq[i], tracedpos[i] );
		Matrix3x4_ConcatTransforms( traced[i], pbones[i].parent == -1 ? g_studio.rotationmatrix : traced[pbones[i].parent], bonematrix );
	}
	if( debug ) R_SkelDebugAdd( e, m_pStudioHeader, f, g_studio.bonestransform, traced );
}

/*
====================
StudioSaveBones

====================
*/
static void R_StudioSaveBonesInner( void );
static void R_StudioSaveBones( void )
{
	PROF_BEGIN( saveStart );
	R_StudioSaveBonesInner();
	PROF_END( PROF_BONES, saveStart );
}

static void R_StudioSaveBonesInner( void )
{
	mstudiobone_t	*pbones;
	int		i;
	vec3_t ragdollMins, ragdollMaxs;

	g_studio.numwounds = g_studio.numpendingwounds = 0;
#if XASH_RAYTRACING
	{
		PROF_BEGIN( flinchStart );
		R_WoundsFlinch( RI.currententity, m_pStudioHeader, g_studio.bonestransform );
		PROF_END( PROF_FLINCH, flinchStart );
	}
#endif
	R_RagdollBones( RI.currententity, m_pStudioHeader, g_studio.bonestransform );
	if( R_RagdollBounds( RI.currententity, ragdollMins, ragdollMaxs ))
		memcpy( g_studio.lighttransform, g_studio.bonestransform, m_pStudioHeader->numbones * sizeof(matrix3x4) );
#if XASH_RAYTRACING
	if( RI.drawWorld && RI.currententity != gEngfuncs.GetViewModel() &&
		RI.currentmodel == RI.currententity->model && !RI.currententity->player )
	{
		g_studio.numwounds = R_WoundsSpheres( RI.currententity, m_pStudioHeader, g_studio.bonestransform,
			g_studio.wounds, WOUND_MAX_SPHERES );
		g_studio.numpendingwounds = R_WoundsPendingCount( RI.currententity );
	}
	if( RI.drawWorld && RI.currentmodel == RI.currententity->model )
		R_FireModel( RI.currententity, m_pStudioHeader, (const matrix3x4 *)g_studio.bonestransform );
#endif
	pbones = (mstudiobone_t *)((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);
	g_studio.cached_numbones = m_pStudioHeader->numbones;

	for( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		Matrix3x4_Copy( g_studio.cached_bonestransform[i], g_studio.bonestransform[i] );
		Matrix3x4_Copy( g_studio.cached_lighttransform[i], g_studio.lighttransform[i] );
		Q_strncpy( g_studio.cached_bonenames[i], pbones[i].name, 32 );
	}
}

/*
====================
StudioBuildNormalTable

NOTE: m_pSubModel must be set
====================
*/
void R_StudioBuildNormalTable( void )
{
	cl_entity_t	*e = RI.currententity;
	mstudiomesh_t	*pmesh;
	int		i, j;

	Assert( m_pSubModel != NULL );

	// reset chrome cache
	for( i = 0; i < m_pStudioHeader->numbones; i++ )
		g_studio.chromeage[i] = 0;

	for( i = 0; i < m_pSubModel->numverts; i++ )
		g_studio.normaltable[i] = -1;

	for( j = 0; j < m_pSubModel->nummesh; j++ )
	{
		short	*ptricmds;

		pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex) + j;
		ptricmds = (short *)((byte *)m_pStudioHeader + pmesh->triindex);

		while(( i = *( ptricmds++ )))
		{
			if( i < 0 ) i = -i;

			for( ; i > 0; i--, ptricmds += 4 )
			{
				if( g_studio.normaltable[ptricmds[0]] < 0 )
					g_studio.normaltable[ptricmds[0]] = ptricmds[1];
			}
		}
	}

	g_studio.chrome_origin[0] = cos( r_glowshellfreq->value * g_studio.time ) * 4000.0f;
	g_studio.chrome_origin[1] = sin( r_glowshellfreq->value * g_studio.time ) * 4000.0f;
	g_studio.chrome_origin[2] = cos( r_glowshellfreq->value * g_studio.time * 0.33f ) * 4000.0f;

	if( e->curstate.rendercolor.r || e->curstate.rendercolor.g || e->curstate.rendercolor.b )
		TriColor4ub( e->curstate.rendercolor.r, e->curstate.rendercolor.g, e->curstate.rendercolor.b, 255 );
	else TriColor4ub( 255, 255, 255, 255 );
}

/*
====================
StudioGenerateNormals

NOTE: m_pSubModel must be set
g_studio.verts must be computed
====================
*/
void R_StudioGenerateNormals( void )
{
	int		v0, v1, v2;
	vec3_t		e0, e1, norm;
	mstudiomesh_t	*pmesh;
	int		i, j;

	Assert( m_pSubModel != NULL );

	for( i = 0; i < m_pSubModel->numverts; i++ )
		VectorClear( g_studio.norms[i] );

	for( j = 0; j < m_pSubModel->nummesh; j++ )
	{
		short	*ptricmds;

		pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex) + j;
		ptricmds = (short *)((byte *)m_pStudioHeader + pmesh->triindex);

		while(( i = *( ptricmds++ )))
		{
			if( i < 0 )
			{
				i = -i;

				if( i > 2 )
				{
					v0 = ptricmds[0]; ptricmds += 4;
					v1 = ptricmds[0]; ptricmds += 4;

					for( i -= 2; i > 0; i--, ptricmds += 4 )
					{
						v2 = ptricmds[0];

						VectorSubtract( g_studio.verts[v1], g_studio.verts[v0], e0 );
						VectorSubtract( g_studio.verts[v2], g_studio.verts[v0], e1 );
						CrossProduct( e1, e0, norm );

						VectorAdd( g_studio.norms[v0], norm, g_studio.norms[v0] );
						VectorAdd( g_studio.norms[v1], norm, g_studio.norms[v1] );
						VectorAdd( g_studio.norms[v2], norm, g_studio.norms[v2] );

						v1 = v2;
					}
				}
				else
				{
					ptricmds += i;
				}
			}
			else
			{
				if( i > 2 )
				{
					qboolean	odd = false;

					v0 = ptricmds[0]; ptricmds += 4;
					v1 = ptricmds[0]; ptricmds += 4;

					for( i -= 2; i > 0; i--, ptricmds += 4 )
					{
						v2 = ptricmds[0];

						VectorSubtract( g_studio.verts[v1], g_studio.verts[v0], e0 );
						VectorSubtract( g_studio.verts[v2], g_studio.verts[v0], e1 );
						CrossProduct( e1, e0, norm );

						VectorAdd( g_studio.norms[v0], norm, g_studio.norms[v0] );
						VectorAdd( g_studio.norms[v1], norm, g_studio.norms[v1] );
						VectorAdd( g_studio.norms[v2], norm, g_studio.norms[v2] );

						if( odd ) v1 = v2;
						else v0 = v2;

						odd = !odd;
					}
				}
				else
				{
					ptricmds += i;
				}
			}
		}
	}

	for( i = 0; i < m_pSubModel->numverts; i++ )
		VectorNormalize( g_studio.norms[i] );
}

/*
====================
StudioSetupChrome

====================
*/
void R_StudioSetupChrome( float *pchrome, int bone, vec3_t normal )
{
	float	n;

	if( g_studio.chromeage[bone] != g_studio.framecount )
	{
#if XASH_RAYTRACING
        if( RT_CVAR_TO_BOOL( rt_classic ) )
        {
#endif
		// calculate vectors from the viewer to the bone. This roughly adjusts for position
		vec3_t	chromeupvec;	// g_studio.chrome t vector in world reference frame
		vec3_t	chromerightvec;	// g_studio.chrome s vector in world reference frame
		vec3_t	tmp;		// vector pointing at bone in world reference frame

		VectorNegate( g_studio.chrome_origin, tmp );
		tmp[0] += g_studio.bonestransform[bone][0][3];
		tmp[1] += g_studio.bonestransform[bone][1][3];
		tmp[2] += g_studio.bonestransform[bone][2][3];

		VectorNormalize( tmp );
		CrossProduct( tmp, RI.vright, chromeupvec );
		VectorNormalize( chromeupvec );
		CrossProduct( tmp, chromeupvec, chromerightvec );
		VectorNormalize( chromerightvec );

		Matrix3x4_VectorIRotate( g_studio.bonestransform[bone], chromeupvec, g_studio.chromeup[bone] );
		Matrix3x4_VectorIRotate( g_studio.bonestransform[bone], chromerightvec, g_studio.chromeright[bone] );

#if XASH_RAYTRACING
        }
        else
        {
        VectorSet( g_studio.chromeup[ bone ], 0, 0, -1 );
        VectorSet( g_studio.chromeright[ bone ], 0, -1, 0 );
        }
#endif

		g_studio.chromeage[bone] = g_studio.framecount;
	}

	// calc s coord
	n = DotProduct( normal, g_studio.chromeright[bone] );
	pchrome[0] = (n + 1.0f) * 32.0f;

	// calc t coord
	n = DotProduct( normal, g_studio.chromeup[bone] );
	pchrome[1] = (n + 1.0f) * 32.0f;
}

/*
====================
StudioCalcAttachments

====================
*/
static void R_StudioCalcAttachments( void )
{
	mstudioattachment_t	*pAtt;
	int		i;
#if XASH_RAYTRACING
	float scale = R_StudioViewmodelScale();
#endif

	// calculate attachment points
	pAtt = (mstudioattachment_t *)((byte *)m_pStudioHeader + m_pStudioHeader->attachmentindex);

	// MDLs allow more attachments than the four exposed by client API 10.
	for( i = 0; i < Q_min( 4, m_pStudioHeader->numattachments ); i++ )
	{
		Matrix3x4_VectorTransform( g_studio.lighttransform[pAtt[i].bone], pAtt[i].org, RI.currententity->attachment[i] );
#if XASH_RAYTRACING
		if( scale != 1.0f )
			R_StudioScaleViewmodelPoint( RI.currententity->attachment[i], scale );
#endif
	}
}

/*
===============
pfnStudioSetupModel

===============
*/
static void R_StudioSetupModel( int bodypart, void **ppbodypart, void **ppsubmodel )
{
	int	index;

	if( bodypart > m_pStudioHeader->numbodyparts )
		bodypart = 0;

	m_pBodyPart = (mstudiobodyparts_t *)((byte *)m_pStudioHeader + m_pStudioHeader->bodypartindex) + bodypart;

	index = RI.currententity->curstate.body / m_pBodyPart->base;
	index = index % m_pBodyPart->nummodels;

	m_pSubModel = (mstudiomodel_t *)((byte *)m_pStudioHeader + m_pBodyPart->modelindex) + index;

	if( ppbodypart ) *ppbodypart = m_pBodyPart;
	if( ppsubmodel ) *ppsubmodel = m_pSubModel;
}

/*
===============
R_StudioCheckBBox

===============
*/
static int R_StudioCheckBBox( void )
{
	if( !RI.currententity || !RI.currentmodel )
		return false;

	return R_StudioComputeBBox( NULL );
}

/*
===============
R_StudioDynamicLight

===============
*/
void R_StudioDynamicLight( cl_entity_t *ent, alight_t *plight )
{
	movevars_t	*mv = gEngfuncs.pfnGetMoveVars();
	vec3_t		lightDir, vecSrc, vecEnd;
	vec3_t		origin, dist, finalLight;
	float		add, radius, total;
	colorVec		light;
	uint		lnum;
	dlight_t		*dl;

	if( !plight || !ent || !ent->model )
		return;

	if( !RI.drawWorld || r_fullbright->value || FBitSet( ent->curstate.effects, EF_FULLBRIGHT ))
	{
		plight->shadelight = 0;
		plight->ambientlight = 192;

		VectorSet( plight->plightvec, 0.0f, 0.0f, -1.0f );
		VectorSet( plight->color, 1.0f, 1.0f, 1.0f );
		return;
	}

	// determine plane to get lightvalues from: ceil or floor
	if( FBitSet( ent->curstate.effects, EF_INVLIGHT ))
		VectorSet( lightDir, 0.0f, 0.0f, 1.0f );
	else VectorSet( lightDir, 0.0f, 0.0f, -1.0f );

	VectorCopy( ent->origin, origin );

	VectorSet( vecSrc, origin[0], origin[1], origin[2] - lightDir[2] * 8.0f );
	light.r = light.g = light.b = light.a = 0;

	if(( mv->skycolor_r + mv->skycolor_g + mv->skycolor_b ) != 0 )
	{
		msurface_t	*psurf = NULL;
		pmtrace_t		trace;

		if( FBitSet( ENGINE_GET_PARM( PARM_FEATURES ), ENGINE_WRITE_LARGE_COORD ))
		{
			vecEnd[0] = origin[0] - mv->skyvec_x * 65536.0f;
			vecEnd[1] = origin[1] - mv->skyvec_y * 65536.0f;
			vecEnd[2] = origin[2] - mv->skyvec_z * 65536.0f;
		}
		else
		{
			vecEnd[0] = origin[0] - mv->skyvec_x * 8192.0f;
			vecEnd[1] = origin[1] - mv->skyvec_y * 8192.0f;
			vecEnd[2] = origin[2] - mv->skyvec_z * 8192.0f;
		}

		trace = gEngfuncs.CL_TraceLine( vecSrc, vecEnd, PM_WORLD_ONLY );
		if( trace.ent > 0 ) psurf = gEngfuncs.EV_TraceSurface( trace.ent, vecSrc, vecEnd );
		else psurf = gEngfuncs.EV_TraceSurface( 0, vecSrc, vecEnd );

		if( FBitSet( ent->model->flags, STUDIO_FORCE_SKYLIGHT ) || ( psurf && FBitSet( psurf->flags, SURF_DRAWSKY )))
		{
			VectorSet( lightDir, mv->skyvec_x, mv->skyvec_y, mv->skyvec_z );

			light.r = gEngfuncs.LightToTexGamma( bound( 0, mv->skycolor_r, 255 ));
			light.g = gEngfuncs.LightToTexGamma( bound( 0, mv->skycolor_g, 255 ));
			light.b = gEngfuncs.LightToTexGamma( bound( 0, mv->skycolor_b, 255 ));
		}
	}

	if(( light.r + light.g + light.b ) < 16 ) // TESTTEST
	{
		colorVec	gcolor;
		float	grad[4];

		VectorScale( lightDir, 2048.0f, vecEnd );
		VectorAdd( vecEnd, vecSrc, vecEnd );

		light = R_LightVec( vecSrc, vecEnd, g_studio.lightspot, g_studio.lightvec );

		if( VectorIsNull( g_studio.lightvec ))
		{
			vecSrc[0] -= 16.0f;
			vecSrc[1] -= 16.0f;
			vecEnd[0] -= 16.0f;
			vecEnd[1] -= 16.0f;

			gcolor = R_LightVec( vecSrc, vecEnd, NULL, NULL );
			grad[0] = ( gcolor.r + gcolor.g + gcolor.b ) / 768.0f;

			vecSrc[0] += 32.0f;
			vecEnd[0] += 32.0f;

			gcolor = R_LightVec( vecSrc, vecEnd, NULL, NULL );
			grad[1] = ( gcolor.r + gcolor.g + gcolor.b ) / 768.0f;

			vecSrc[1] += 32.0f;
			vecEnd[1] += 32.0f;

			gcolor = R_LightVec( vecSrc, vecEnd, NULL, NULL );
			grad[2] = ( gcolor.r + gcolor.g + gcolor.b ) / 768.0f;

			vecSrc[0] -= 32.0f;
			vecEnd[0] -= 32.0f;

			gcolor = R_LightVec( vecSrc, vecEnd, NULL, NULL );
			grad[3] = ( gcolor.r + gcolor.g + gcolor.b ) / 768.0f;

			lightDir[0] = grad[0] - grad[1] - grad[2] + grad[3];
			lightDir[1] = grad[1] + grad[0] - grad[2] - grad[3];
			VectorNormalize( lightDir );
		}
		else
		{
			VectorCopy( g_studio.lightvec, lightDir );
		}
	}

	VectorSet( finalLight, light.r, light.g, light.b );
	ent->cvFloorColor = light;

	total = Q_max( Q_max( light.r, light.g ), light.b );
	if( total == 0.0f ) total = 1.0f;

	// scale lightdir by light intentsity
	VectorScale( lightDir, total, lightDir );

	for( lnum = 0; lnum < MAX_DLIGHTS; lnum++ )
	{
		dl = gEngfuncs.GetDynamicLight( lnum );

		if( dl->die < g_studio.time || !r_dynamic->value )
			continue;

		VectorSubtract( ent->origin, dl->origin, dist );

		radius = VectorLength( dist );
		add = (dl->radius - radius);

		if( add > 0.0f )
		{
			total += add;

			if( radius > 1.0f )
				VectorScale( dist, ( add / radius ), dist );
			else VectorScale( dist, add, dist );

			VectorAdd( lightDir, dist, lightDir );

			finalLight[0] += gEngfuncs.LightToTexGamma( dl->color.r ) * ( add / 256.0f ) * 2.0f;
			finalLight[1] += gEngfuncs.LightToTexGamma( dl->color.g ) * ( add / 256.0f ) * 2.0f;
			finalLight[2] += gEngfuncs.LightToTexGamma( dl->color.b ) * ( add / 256.0f ) * 2.0f;
		}
	}

	if( FBitSet( ent->model->flags, STUDIO_AMBIENT_LIGHT ))
		add = 0.6f;
	else add = 0.9f;

	VectorScale( lightDir, add, lightDir );

	plight->shadelight = VectorLength( lightDir );
	plight->ambientlight = total - plight->shadelight;

	total = Q_max( Q_max( finalLight[0], finalLight[1] ), finalLight[2] );

	if( total > 0.0f )
	{
		plight->color[0] = finalLight[0] * ( 1.0f / total );
		plight->color[1] = finalLight[1] * ( 1.0f / total );
		plight->color[2] = finalLight[2] * ( 1.0f / total );
	}
	else VectorSet( plight->color, 1.0f, 1.0f, 1.0f );

	if( plight->ambientlight > 128 )
		plight->ambientlight = 128;

	if( plight->ambientlight + plight->shadelight > 255 )
		plight->shadelight = 255 - plight->ambientlight;

	VectorNormalize2( lightDir, plight->plightvec );
}

/*
===============
pfnStudioEntityLight

===============
*/
void R_StudioEntityLight( alight_t *lightinfo )
{
	int		lnum, i, j, k;
	float		minstrength, dist2, f, r2;
	float		lstrength[MAX_LOCALLIGHTS];
	cl_entity_t	*ent = RI.currententity;
	vec3_t		mid, origin, pos;
	dlight_t		*el;

	g_studio.numlocallights = 0;

	if( !ent || !r_dynamic->value )
		return;

	for( i = 0; i < MAX_LOCALLIGHTS; i++ )
		lstrength[i] = 0;

	Matrix3x4_OriginFromMatrix( g_studio.rotationmatrix, origin );
	dist2 = 1000000.0f;
	k = 0;

	for( lnum = 0; lnum < MAX_ELIGHTS; lnum++ )
	{
		el = gEngfuncs.GetEntityLight( lnum );

		if( el->die < g_studio.time || el->radius <= 0.0f )
			continue;

		if(BEAMENT_ENTITY( el->key ) == ent->index )
		{
			int	att = BEAMENT_ATTACHMENT( el->key );

			if( att ) VectorCopy( ent->attachment[att], el->origin );
			else VectorCopy( ent->origin, el->origin );
		}

		VectorCopy( el->origin, pos );
		VectorSubtract( origin, el->origin, mid );

		f = DotProduct( mid, mid );
		r2 = el->radius * el->radius;

		if( f > r2 ) minstrength = r2 / f;
		else minstrength = 1.0f;

		if( minstrength > 0.05f )
		{
			if( g_studio.numlocallights >= MAX_LOCALLIGHTS )
			{
				for( j = 0, k = -1; j < g_studio.numlocallights; j++ )
				{
					if( lstrength[j] < dist2 && lstrength[j] < minstrength )
					{
						dist2 = lstrength[j];
						k = j;
					}
				}
			}
			else k = g_studio.numlocallights;

			if( k != -1 )
			{
				g_studio.locallightcolor[k].r = gEngfuncs.LightToTexGamma( el->color.r );
				g_studio.locallightcolor[k].g = gEngfuncs.LightToTexGamma( el->color.g );
				g_studio.locallightcolor[k].b = gEngfuncs.LightToTexGamma( el->color.b );
				g_studio.locallightR2[k] = r2;
				g_studio.locallight[k] = el;
				lstrength[k] = minstrength;

				if( k >= g_studio.numlocallights )
					g_studio.numlocallights = k + 1;
			}
		}
	}
}

/*
===============
R_StudioSetupLighting

===============
*/
void R_StudioSetupLighting( alight_t *plight )
{
	float	scale = 1.0f;
	int	i;

	if( !m_pStudioHeader || !plight )
		return;

	if( RI.currententity != NULL )
		scale = RI.currententity->curstate.scale;

	g_studio.ambientlight = plight->ambientlight;
	g_studio.shadelight = plight->shadelight;
	VectorCopy( plight->plightvec, g_studio.lightvec );

	for( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		Matrix3x4_VectorIRotate( g_studio.lighttransform[i], plight->plightvec, g_studio.blightvec[i] );
		if( scale > 1.0f ) VectorNormalize( g_studio.blightvec[i] ); // in case model may be scaled
	}

	VectorCopy( plight->color, g_studio.lightcolor );
}

/*
===============
R_StudioLighting

===============
*/
void R_StudioLighting( float *lv, int bone, int flags, vec3_t normal )
{
	float 	illum;

	if( FBitSet( flags, STUDIO_NF_FULLBRIGHT ))
	{
		*lv = 1.0f;
		return;
	}

	illum = g_studio.ambientlight;

	if( FBitSet( flags, STUDIO_NF_FLATSHADE ))
	{
		illum += g_studio.shadelight * 0.8f;
	}
	else
	{
		float	r, lightcos;

		if( bone != -1 ) lightcos = DotProduct( normal, g_studio.blightvec[bone] );
		else lightcos = DotProduct( normal, g_studio.lightvec ); // -1 colinear, 1 opposite
		if( lightcos > 1.0f ) lightcos = 1.0f;

		illum += g_studio.shadelight;

		r = SHADE_LAMBERT;

 		// do modified hemispherical lighting
		if( r <= 1.0f )
		{
			r += 1.0f;
			lightcos = (( r - 1.0f ) - lightcos) / r;
			if( lightcos > 0.0f )
				illum += g_studio.shadelight * lightcos;
		}
		else
		{
			lightcos = (lightcos + ( r - 1.0f )) / r;
			if( lightcos > 0.0f )
				illum -= g_studio.shadelight * lightcos;
		}

		illum = Q_max( illum, 0.0f );
	}

	illum = Q_min( illum, 255.0f );
	*lv = illum * (1.0f / 255.0f);
}

/*
====================
R_LightLambert

====================
*/
void R_LightLambert( vec4_t light[MAX_LOCALLIGHTS], vec3_t normal, vec3_t color, byte *out )
{
	vec3_t	finalLight;
	vec3_t	localLight;
	int	i;

	VectorCopy( color, finalLight );

	for( i = 0; i < g_studio.numlocallights; i++ )
	{
		float	r, r2;

		if( tr.fFlipViewModel )
			r = DotProduct( normal, light[i] );
		else r = -DotProduct( normal, light[i] );

		if( r > 0.0f )
		{
			if( light[i][3] == 0.0f )
			{
				r2 = DotProduct( light[i], light[i] );

				if( r2 > 0.0f )
					light[i][3] = g_studio.locallightR2[i] / ( r2 * sqrt( r2 ));
				else light[i][3] = 0.0001f;
			}

			localLight[0] = Q_min( g_studio.locallightcolor[i].r * r * light[i][3], 255.0f );
			localLight[1] = Q_min( g_studio.locallightcolor[i].g * r * light[i][3], 255.0f );
			localLight[2] = Q_min( g_studio.locallightcolor[i].b * r * light[i][3], 255.0f );
			VectorScale( localLight, ( 1.0f / 255.0f ), localLight );

			finalLight[0] = Q_min( finalLight[0] + localLight[0], 1.0f );
			finalLight[1] = Q_min( finalLight[1] + localLight[1], 1.0f );
			finalLight[2] = Q_min( finalLight[2] + localLight[2], 1.0f );
		}
	}

	out[0] = finalLight[0] * 255;
	out[1] = finalLight[1] * 255;
	out[2] = finalLight[2] * 255;
}

static void R_StudioSetColorBegin(short *ptricmds, vec3_t *pstudionorms )
{
	float	*lv = (float *)g_studio.lightvalues[ptricmds[1]];
	rgba_t color;

	if( g_studio.numlocallights )
	{
		color[3] = tr.blend * 255;
		R_LightLambert( g_studio.lightpos[ptricmds[0]], pstudionorms[ptricmds[1]], lv, color );
		pglColor4ubv( color );
	}
	else
	{
		if( RI.currententity->curstate.rendermode == kRenderTransColor )
		{
			color[3] = tr.blend * 255;
			VectorCopy( (byte*)&RI.currententity->curstate.rendercolor, color );
			pglColor4ubv( color );
		}
		else pglColor4f( lv[0], lv[1], lv[2], tr.blend );
	}
}

static void R_StudioSetColorArray(short *ptricmds, vec3_t *pstudionorms, byte *color )
{
	float	*lv = (float *)g_studio.lightvalues[ptricmds[1]];

	color[3] = tr.blend * 255;

	if( g_studio.numlocallights )
		R_LightLambert( g_studio.lightpos[ptricmds[0]], pstudionorms[ptricmds[1]], lv, color );
	else
	{
		if( RI.currententity->curstate.rendermode == kRenderTransColor )
			VectorCopy(  (byte*)&RI.currententity->curstate.rendercolor, color );
		else
		{
			color[0] = lv[0] * 255;
			color[1] = lv[1] * 255;
			color[2] = lv[2] * 255;
		}
	}
}

/*
====================
R_LightStrength

====================
*/
void R_LightStrength( int bone, vec3_t localpos, vec4_t light[MAX_LOCALLIGHTS] )
{
	int	i;

	if( g_studio.lightage[bone] != g_studio.framecount )
	{
		for( i = 0; i < g_studio.numlocallights; i++ )
		{
			dlight_t *el = g_studio.locallight[i];
			Matrix3x4_VectorITransform( g_studio.lighttransform[bone], el->origin, g_studio.lightbonepos[bone][i] );
		}

		g_studio.lightage[bone] = g_studio.framecount;
	}

	for( i = 0; i < g_studio.numlocallights; i++ )
	{
		VectorSubtract( localpos, g_studio.lightbonepos[bone][i], light[i] );
		light[i][3] = 0.0f;
	}
}

/*
===============
R_StudioSetupSkin

===============
*/
static void R_StudioSetupSkin( studiohdr_t *ptexturehdr, int index )
{
	mstudiotexture_t	*ptexture = NULL;

	if( FBitSet( g_nForceFaceFlags, STUDIO_NF_CHROME ))
		return;

	if( ptexturehdr == NULL )
		return;

	// NOTE: user may ignore to call StudioRemapColors and remap_info will be unavailable
	if( m_fDoRemap ) ptexture = gEngfuncs.CL_GetRemapInfoForEntity( RI.currententity )->ptexture;
	if( !ptexture ) ptexture = (mstudiotexture_t *)((byte *)ptexturehdr + ptexturehdr->textureindex); // fallback

	if( r_lightmap->value && !r_fullbright->value )
		GL_Bind( XASH_TEXTURE0, tr.whiteTexture );
	else GL_Bind( XASH_TEXTURE0, ptexture[index].index );
}

/*
===============
R_StudioGetTexture

Doesn't changes studio global state at all
===============
*/
mstudiotexture_t *R_StudioGetTexture( cl_entity_t *e )
{
	mstudiotexture_t	*ptexture;
	studiohdr_t	*phdr, *thdr;

	if(( phdr = gEngfuncs.Mod_Extradata( mod_studio, e->model )) == NULL )
		return NULL;

	thdr = m_pStudioHeader;
	if( !thdr ) return NULL;

	if( m_fDoRemap ) ptexture = gEngfuncs.CL_GetRemapInfoForEntity( e )->ptexture;
	else ptexture = (mstudiotexture_t *)((byte *)thdr + thdr->textureindex);

	return ptexture;
}

void R_StudioSetRenderamt( int iRenderamt )
{
	if( !RI.currententity ) return;

	RI.currententity->curstate.renderamt = iRenderamt;
	tr.blend = CL_FxBlend( RI.currententity ) / 255.0f;
}

/*
===============
R_StudioSetCullState

sets true for enable backculling (for left-hand viewmodel)
===============
*/
void R_StudioSetCullState( int iCull )
{
	g_iBackFaceCull = iCull;
}

/*
===============
R_StudioRenderShadow

just a prefab for render shadow
===============
*/
void R_StudioRenderShadow( int iSprite, float *p1, float *p2, float *p3, float *p4 )
{
	if( !p1 || !p2 || !p3 || !p4 )
		return;

	if( TriSpriteTexture( gEngfuncs.pfnGetModelByIndex( iSprite ), 0 ))
	{
		TriRenderMode( kRenderTransAlpha );
		TriColor4f( 0.0f, 0.0f, 0.0f, 1.0f );

		pglBegin( GL_QUADS );
			pglTexCoord2f( 0.0f, 0.0f );
			pglVertex3fv( p1 );
			pglTexCoord2f( 0.0f, 1.0f );
			pglVertex3fv( p2 );
			pglTexCoord2f( 1.0f, 1.0f );
			pglVertex3fv( p3 );
			pglTexCoord2f( 1.0f, 0.0f );
			pglVertex3fv( p4 );
		pglEnd();

		TriRenderMode( kRenderNormal );
	}
}

/*
===============
R_StudioMeshCompare

Sorting opaque entities by model type
===============
*/
static int R_StudioMeshCompare( const void *a, const void *b )
{
	const sortedmesh_t *meshA = (const sortedmesh_t *)a;
	const sortedmesh_t *meshB = (const sortedmesh_t *)b;
	const qboolean additiveA = FBitSet( meshA->flags, STUDIO_NF_ADDITIVE );
	const qboolean additiveB = FBitSet( meshB->flags, STUDIO_NF_ADDITIVE );
	const qboolean maskedA = FBitSet( meshA->flags, STUDIO_NF_MASKED );
	const qboolean maskedB = FBitSet( meshB->flags, STUDIO_NF_MASKED );

	if( additiveA != additiveB )
		return additiveA ? 1 : -1;

	if( maskedA != maskedB )
		return maskedA ? -1 : 1;

	return 0;
}

/*
===============
R_StudioDrawNormalMesh

generic path
===============
*/
#if XASH_RAYTRACING
// ---- bulk submission: build a mesh's vertices and indices here, hand them over in one call ----
void RT_ImScratchTriangles( const RgPrimitiveVertex *v, uint32_t vertexCount, const uint32_t *indices,
	uint32_t indexCount, const RgFloat2D *layer1 );
static RgPrimitiveVertex *s_bulkVerts;
static uint32_t *s_bulkIdx;
static RgFloat2D *s_bulkLayer1;
static int s_bulkVertCap, s_bulkIdxCap, s_bulkLayer1Cap;
static cvar_t *r_studio_bulk;

static qboolean R_StudioBulkReserve( int verts, int indices, qboolean layer1 )
{
	if( verts > s_bulkVertCap )
	{
		RgPrimitiveVertex *p = realloc( s_bulkVerts, verts * 2 * sizeof( *p ));
		if( !p ) return false;
		s_bulkVerts = p; s_bulkVertCap = verts * 2;
	}
	if( indices > s_bulkIdxCap )
	{
		uint32_t *p = realloc( s_bulkIdx, indices * 2 * sizeof( *p ));
		if( !p ) return false;
		s_bulkIdx = p; s_bulkIdxCap = indices * 2;
	}
	if( layer1 && verts > s_bulkLayer1Cap )
	{
		RgFloat2D *p = realloc( s_bulkLayer1, verts * 2 * sizeof( *p ));
		if( !p ) return false;
		s_bulkLayer1 = p; s_bulkLayer1Cap = verts * 2;
	}
	return true;
}

static qboolean R_StudioBulkEnabled( void )
{
	if( !r_studio_bulk )
		r_studio_bulk = gEngfuncs.Cvar_Get( "r_studio_bulk", "1", 0, "Submit studio meshes to the renderer in bulk" );
	return r_studio_bulk->value != 0.0f;
}

static uint32_t R_PackColorF( float r, float g, float b, float a )
{
	// for each corner of every model: all four at once, cut off and limited to 0 to 255
	__m128i	c = _mm_cvttps_epi32( _mm_mul_ps( _mm_set_ps( a, b, g, r ), _mm_set1_ps( 255.0f )));

	c = _mm_packs_epi32( c, c );
	return (uint32_t)_mm_cvtsi128_si32( _mm_packus_epi16( c, c ));
}

// the color R_StudioSetColorBegin would set for this vertex
static uint32_t R_StudioBulkColor( const short *cmd, vec3_t *pstudionorms )
{
	float *lv = (float *)g_studio.lightvalues[cmd[1]];
	if( g_studio.numlocallights )
	{
		rgba_t color;
		color[3] = tr.blend * 255;
		R_LightLambert( g_studio.lightpos[cmd[0]], pstudionorms[cmd[1]], lv, color );
		return ((uint32_t)color[3] << 24 ) | ((uint32_t)color[2] << 16 ) | ((uint32_t)color[1] << 8 ) | color[0];
	}
	if( RI.currententity->curstate.rendermode == kRenderTransColor )
	{
		const byte *rc = (const byte *)&RI.currententity->curstate.rendercolor;
		const int a = (int)( tr.blend * 255 ) & 255;
		return ((uint32_t)a << 24 ) | ((uint32_t)rc[2] << 16 ) | ((uint32_t)rc[1] << 8 ) | rc[0];
	}
	return R_PackColorF( lv[0], lv[1], lv[2], tr.blend );
}

// the plain normal / float-UV mesh, strips and fans turned into the indices the
// immediate path would have produced
static qboolean s_bisectActive = false;
static int      s_stillMesh = -1;	// is kept while it is drawn, see gl_still.c
static byte     s_bisectVertUpper[MAXSTUDIOVERTS];

static void R_StudioDrawMeshBulk( short *ptricmds, vec3_t *pstudionorms, float s, float t, qboolean floatUV )
{
	// where the renderer makes the normals itself, a vertex belongs to one triangle
	const still_layout_t	*l = R_StillLayout( ptricmds, RT_CVAR_TO_BOOL( rt_norms_studio ));
	const uint32_t		*indices;
	int			i, ni;

	if( !l || !l->numindices || !R_StudioBulkReserve( l->numcorners, l->numindices, false ))
		return;

	for( i = 0; i < l->numcorners; i++ )
	{
		const short *cmd = l->corners[i];
		RgPrimitiveVertex *o = &s_bulkVerts[i];

		memset( o, 0, sizeof( *o ));
		VectorCopy( g_studio.verts[cmd[0]], o->position );
		VectorCopy( g_studio.norms[cmd[0]], o->normal );
		o->tangent[2] = 1.0f;
		if( floatUV )
		{
			o->texCoord[0] = HalfToFloat( cmd[2] );
			o->texCoord[1] = HalfToFloat( cmd[3] );
		}
		else
		{
			o->texCoord[0] = cmd[2] * s;
			o->texCoord[1] = cmd[3] * t;
		}
		o->color = R_StudioBulkColor( cmd, pstudionorms );
	}

	indices = l->indices;
	ni = l->numindices;
	if( s_bisectActive )
	{
		for( i = ni = 0; i < l->numindices; i += 3 )
		{
			const uint32_t	*k = &l->indices[i];
			const byte	u = s_bisectVertUpper[l->corners[k[0]][0]];

			if( u != s_bisectVertUpper[l->corners[k[1]][0]] || u != s_bisectVertUpper[l->corners[k[2]][0]] ) continue;
			VectorCopy( k, &s_bulkIdx[ni] );
			ni += 3;
		}
		indices = s_bulkIdx;
	}
	if( ni > 0 )
	{
		if( s_stillMesh >= 0 ) R_StillRecord( s_stillMesh, s_bulkVerts, l->numcorners, indices, ni, NULL );
		RT_DrawReady( s_bulkVerts, l->numcorners, indices, ni );	// a part of its own, see curStudioGlend
	}
	rt_state.curStudioGlend++;
}
#endif

_inline void R_StudioDrawNormalMesh( short *ptricmds, vec3_t *pstudionorms, float s, float t )
{
	float	*lv;
	int	i;

	while(( i = *( ptricmds++ )))
	{
		if( i < 0 )
		{
			pglBegin( GL_TRIANGLE_FAN );
			i = -i;
		}
		else pglBegin( GL_TRIANGLE_STRIP );

		for( ; i > 0; i--, ptricmds += 4 )
		{
			R_StudioSetColorBegin( ptricmds, pstudionorms );
#if XASH_RAYTRACING
            pglNormal3fv( g_studio.norms[ ptricmds[ 0 ] ] );
#endif
			pglTexCoord2f( ptricmds[2] * s, ptricmds[3] * t );
			pglVertex3fv( g_studio.verts[ptricmds[0]] );
		}

		pglEnd();

#if XASH_RAYTRACING
        rt_state.curStudioGlend++;
#endif
    }
}

/*
===============
R_StudioDrawNormalMesh

generic path
===============
*/
_inline void R_StudioDrawFloatMesh( short *ptricmds, vec3_t *pstudionorms )
{
	float	*lv;
	int	i;

	while(( i = *( ptricmds++ )))
	{
		if( i < 0 )
		{
			pglBegin( GL_TRIANGLE_FAN );
			i = -i;
		}
		else pglBegin( GL_TRIANGLE_STRIP );

		for( ; i > 0; i--, ptricmds += 4 )
		{
			R_StudioSetColorBegin( ptricmds, pstudionorms );
			pglTexCoord2f( HalfToFloat( ptricmds[2] ), HalfToFloat( ptricmds[3] ));
#if XASH_RAYTRACING
            pglNormal3fv( g_studio.norms[ ptricmds[ 0 ] ] );
#endif
			pglVertex3fv( g_studio.verts[ptricmds[0]] );
		}

		pglEnd();

#if XASH_RAYTRACING
        rt_state.curStudioGlend++;
#endif
	}
}

/*
===============
R_StudioDrawNormalMesh

generic path
===============
*/
_inline void R_StudioDrawChromeMesh( short *ptricmds, vec3_t *pstudionorms, float s, float t, float scale )
{
	float	*lv, *av;
	int	i, idx;
	qboolean	glowShell = (scale > 0.0f) ? true : false;
	vec3_t	vert;

	while(( i = *( ptricmds++ )))
	{
		if( i < 0 )
		{
			pglBegin( GL_TRIANGLE_FAN );
			i = -i;
		}
		else pglBegin( GL_TRIANGLE_STRIP );

		for( ; i > 0; i--, ptricmds += 4 )
		{
			if( glowShell )
			{
				color24 *clr = &RI.currententity->curstate.rendercolor;

				idx = g_studio.normaltable[ptricmds[0]];
				av = g_studio.verts[ptricmds[0]];
				lv = g_studio.norms[ptricmds[0]];
				VectorMA( av, scale, lv, vert );
#if XASH_RAYTRACING
                pglNormal3fv( g_studio.norms[ ptricmds[ 0 ] ] );
#endif
				pglColor4ub( clr->r, clr->g, clr->b, 255 );
				pglTexCoord2f( g_studio.chrome[idx][0] * s, g_studio.chrome[idx][1] * t );
				pglVertex3fv( vert );
			}
			else
			{
				idx = ptricmds[1];
				lv = (float *)g_studio.lightvalues[ptricmds[1]];
				R_StudioSetColorBegin( ptricmds, pstudionorms );
#if XASH_RAYTRACING
                pglNormal3fv( g_studio.norms[ ptricmds[ 0 ] ] );
#endif
				pglTexCoord2f( g_studio.chrome[idx][0] * s, g_studio.chrome[idx][1] * t );
				pglVertex3fv( g_studio.verts[ptricmds[0]] );
			}
		}

		pglEnd();

#if XASH_RAYTRACING
        rt_state.curStudioGlend++;
#endif
	}
}


_inline int R_StudioBuildIndices( qboolean tri_strip, int vertexState )
{
	// build in indices
	if( vertexState++ < 3 )
	{
		g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts;
	}
	else if( tri_strip )
	{
		// flip triangles between clockwise and counter clockwise
		if( vertexState & 1 )
		{
			// draw triangle [n-2 n-1 n]
			g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts - 2;
			g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts - 1;
			g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts;
		}
		else
		{
			// draw triangle [n-1 n-2 n]
			g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts - 1;
			g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts - 2;
			g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts;
		}
	}
	else
	{
		// draw triangle fan [0 n-1 n]
		g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts - ( vertexState - 1 );
		g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts - 1;
		g_studio.arrayelems[g_studio.numelems++] = g_studio.numverts;
	}

	return vertexState;
}

/*
===============
R_StudioDrawNormalMesh

generic path
===============
*/
_inline void R_StudioBuildArrayNormalMesh( short *ptricmds, vec3_t *pstudionorms, float s, float t )
{
	float	*lv;
	int	i;
	float alpha = tr.blend;

	while(( i = *( ptricmds++ )))
	{
		int vertexState = 0;
		qboolean tri_strip = true;

		if( i < 0 )
		{
			tri_strip = false;
			i = -i;
		}

		for( ; i > 0; i--, ptricmds += 4 )
		{
			GLubyte *cl;
			cl = g_studio.arraycolor[g_studio.numverts];
			lv = (float *)g_studio.lightvalues[ptricmds[1]];

			vertexState = R_StudioBuildIndices( tri_strip, vertexState );

			R_StudioSetColorArray( ptricmds, pstudionorms, cl );

			g_studio.arraycoord[g_studio.numverts][0] = ptricmds[2] * s;
			g_studio.arraycoord[g_studio.numverts][1] = ptricmds[3] * t;

			VectorCopy( g_studio.verts[ptricmds[0]], g_studio.arrayverts[g_studio.numverts] );
			g_studio.numverts++;
		}
	}
}

/*
===============
R_StudioDrawNormalMesh

generic path
===============
*/
_inline void R_StudioBuildArrayFloatMesh( short *ptricmds, vec3_t *pstudionorms )
{
	float	*lv;
	int	i;
	float alpha = tr.blend;

	while(( i = *( ptricmds++ )))
	{
		int vertexState = 0;
		qboolean tri_strip = true;

		if( i < 0 )
		{
			tri_strip = false;
			i = -i;
		}

		for( ; i > 0; i--, ptricmds += 4 )
		{
			GLubyte *cl;
			cl = g_studio.arraycolor[g_studio.numverts];
			lv = (float *)g_studio.lightvalues[ptricmds[1]];

			vertexState = R_StudioBuildIndices( tri_strip, vertexState );

			R_StudioSetColorArray( ptricmds, pstudionorms, cl );

			g_studio.arraycoord[g_studio.numverts][0] = HalfToFloat( ptricmds[2] );
			g_studio.arraycoord[g_studio.numverts][1] = HalfToFloat( ptricmds[3] );

			VectorCopy( g_studio.verts[ptricmds[0]], g_studio.arrayverts[g_studio.numverts] );
			g_studio.numverts++;
		}
	}
}

/*
===============
R_StudioDrawNormalMesh

generic path
===============
*/
_inline void R_StudioBuildArrayChromeMesh( short *ptricmds, vec3_t *pstudionorms, float s, float t, float scale )
{
	float	*lv, *av;
	int	i, idx;
	qboolean	glowShell = (scale > 0.0f) ? true : false;
	vec3_t	vert;
	float alpha = tr.blend;

	while(( i = *( ptricmds++ )))
	{
		int vertexState = 0;
		qboolean tri_strip = true;

		if( i < 0 )
		{
			tri_strip = false;
			i = -i;
		}

		for( ; i > 0; i--, ptricmds += 4 )
		{
			GLubyte *cl;
			cl = g_studio.arraycolor[g_studio.numverts];
			lv = (float *)g_studio.lightvalues[ptricmds[1]];

			vertexState = R_StudioBuildIndices( tri_strip, vertexState );

			if( glowShell )
			{
				idx = g_studio.normaltable[ptricmds[0]];
				av = g_studio.verts[ptricmds[0]];
				lv = g_studio.norms[ptricmds[0]];

				cl[0] = RI.currententity->curstate.rendercolor.r;
				cl[1] = RI.currententity->curstate.rendercolor.g;
				cl[2] = RI.currententity->curstate.rendercolor.b;
				cl[3] = 255;

				VectorMA( av, scale, lv, vert );
				VectorCopy( vert, g_studio.arrayverts[g_studio.numverts] );
			}
			else
			{
				idx = ptricmds[1];
				R_StudioSetColorArray( ptricmds, pstudionorms, cl );

				VectorCopy( g_studio.verts[ptricmds[0]], g_studio.arrayverts[g_studio.numverts] );
			}

			g_studio.arraycoord[g_studio.numverts][0] = g_studio.chrome[idx][0] * s;
			g_studio.arraycoord[g_studio.numverts][1] = g_studio.chrome[idx][1] * t;

			g_studio.numverts++;
		}
	}
}

_inline void R_StudioDrawArrays( uint startverts, uint startelems )
{
	pglEnableClientState( GL_VERTEX_ARRAY );
	pglVertexPointer( 3, GL_FLOAT, 12, g_studio.arrayverts );

	pglEnableClientState( GL_TEXTURE_COORD_ARRAY );
	pglTexCoordPointer( 2, GL_FLOAT, 0, g_studio.arraycoord );

	if( !( g_nForceFaceFlags & STUDIO_NF_CHROME ) )
	{
		pglEnableClientState( GL_COLOR_ARRAY );
		pglColorPointer( 4, GL_UNSIGNED_BYTE, 0, g_studio.arraycolor );
	}

#if !defined XASH_NANOGL || defined XASH_WES && XASH_EMSCRIPTEN // WebGL need to know array sizes
	if( pglDrawRangeElements )
		pglDrawRangeElements( GL_TRIANGLES, startverts, g_studio.numverts,
			g_studio.numelems - startelems, GL_UNSIGNED_SHORT, &g_studio.arrayelems[startelems] );
	else
#endif
		pglDrawElements( GL_TRIANGLES, g_studio.numelems - startelems, GL_UNSIGNED_SHORT, &g_studio.arrayelems[startelems] );
	pglDisableClientState( GL_VERTEX_ARRAY );
	pglDisableClientState( GL_TEXTURE_COORD_ARRAY );
	if( !( g_nForceFaceFlags & STUDIO_NF_CHROME ) )
		pglDisableClientState( GL_COLOR_ARRAY );
}

#if XASH_RAYTRACING
/*
===============
Impact wounds

Wounded meshes are drawn as triangle lists: triangles near a wound are split until
their edges are short enough to carry the wound's shape, and every vertex gets the
damage at its position in the color alpha. RayTracedGL1 turns that into open flesh
(RG_MESH_PRIMITIVE_WOUND_LAYER1, layer 1 = flesh texture).
===============
*/
void RT_ImScratchTexCoordLayer1( float u, float v );

// the wounds that can reach the mesh being drawn (a subset of g_studio.wounds)
static wound_sphere_t s_woundList[WOUND_MAX_SPHERES];
static int s_woundCount;
static unsigned long long s_woundMask;

// A vertex during subdivision. b1, b2: barycentric position in the original triangle.
typedef struct
{
	vec3_t	p, n;
	float	u, v;
	float	w;
	float	b1, b2;
} woundvert_t;

// A cached output vertex: where it sits in its original triangle, and everything about
// the wound that does not change while the wound set stays the same. Positions, normals
// and lighting are rebuilt every frame from the skinned corners.
typedef struct
{
	short	vi[3], li[3];	// corner vertex / light indices
	float	b1, b2;
	float	u, v;
	float	w;
	float	sink;		// 0..1, times the depth setting
	float	maxdepth;		// no deeper than the body is thick here
	float	ga, gb;		// normal tilt along the triangle's two edges, times the depth setting
} woundcv_t;

typedef struct
{
	int		entity;
	const model_t	*model;
	const short	*mesh;
	int		revision;
	unsigned long long mask;
	int		lod;
	float		tess;
	int		frame;
	int		count, cap;
	woundcv_t	*v;
} woundcache_t;

#define WOUND_CACHE 256
static woundcache_t s_woundCache[WOUND_CACHE];
static int s_woundCacheFrame;

// the original triangle being subdivided while a cache entry is built
static struct
{
	short	vi[3], li[3];
	vec3_t	p[3];
	woundcache_t *out;
} s_woundTri;

// which way the surface sinks at each vertex, and how far it may. Must not differ between
// vertices at the same point or wounds open gaps along hard edges. Legacy models share their
// normals, modern ones bring vectors for it
static vec3_t s_woundDir[MAXSTUDIOVERTS];
static float s_woundLimit[MAXSTUDIOVERTS];
static const vec3_t *s_woundDirs;	// s_woundDir or the normals

static float R_StudioWoundAmount( const vec3_t p )
{
	float sum = 0.0f;
	int i;
	for( i = 0; i < s_woundCount; i++ )
	{
		const wound_sphere_t *s = &s_woundList[i];
		vec3_t d;
		float d2;
		VectorSubtract( p, s->center, d );
		d2 = DotProduct( d, d );
		if( d2 < s->radius * s->radius )
			sum += s->strength * ( 1.0f - sqrtf( d2 ) / s->radius );
	}
	return Q_min( sum, 1.0f );
}

// Whether an edge gets split. Only its own two ends decide, so the triangles on both sides always agree
// and no gap can open between a split and an unsplit neighbour.
static qboolean R_StudioWoundSplitsEdge( const woundvert_t *a, const woundvert_t *b, float tess2 )
{
	vec3_t d;
	float len2;
	int i;
	// (nothing to gain inside a wound's saturated, flat-bottomed middle)
	if( a->w >= 0.98f && b->w >= 0.98f )
		return false;
	VectorSubtract( b->p, a->p, d );
	len2 = DotProduct( d, d );
	if( len2 <= tess2 )
		return false;
	for( i = 0; i < s_woundCount; i++ )
	{
		vec3_t to, q;
		float f;
		VectorSubtract( s_woundList[i].center, a->p, to );
		f = bound( 0.0f, DotProduct( to, d ) / len2, 1.0f );
		VectorMA( a->p, f, d, q );
		if( VectorDistance2( q, s_woundList[i].center ) < s_woundList[i].radius * s_woundList[i].radius )
			return true;
	}
	return false;
}

static qboolean R_StudioWoundNear( const woundvert_t *a, const woundvert_t *b, const woundvert_t *c )
{
	vec3_t g;
	float r;
	int i;
	for( i = 0; i < 3; i++ )
		g[i] = ( a->p[i] + b->p[i] + c->p[i] ) * ( 1.0f / 3.0f );
	r = sqrtf( Q_max( Q_max( VectorDistance2( g, a->p ), VectorDistance2( g, b->p )), VectorDistance2( g, c->p )));
	for( i = 0; i < s_woundCount; i++ )
	{
		const float reach = s_woundList[i].radius + r;
		if( VectorDistance2( g, s_woundList[i].center ) < reach * reach )
			return true;
	}
	return false;
}

static void R_StudioWoundMid( const woundvert_t *a, const woundvert_t *b, woundvert_t *out )
{
	int i;
	for( i = 0; i < 3; i++ )
	{
		out->p[i] = 0.5f * ( a->p[i] + b->p[i] );
		out->n[i] = 0.5f * ( a->n[i] + b->n[i] );
	}
	VectorNormalize( out->n );
	out->u = 0.5f * ( a->u + b->u );
	out->v = 0.5f * ( a->v + b->v );
	out->b1 = 0.5f * ( a->b1 + b->b1 );
	out->b2 = 0.5f * ( a->b2 + b->b2 );
	out->w = R_StudioWoundAmount( out->p );
}

// how deep the surface sinks for a damage amount: nothing at the stained edge, full in the hole
static float R_StudioWoundSink( float w )
{
	const float t = bound( 0.0f, ( w - 0.12f ) / 0.7f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// the damage gradient (points to the wound centers); zero where the damage is saturated
static void R_StudioWoundGradient( const vec3_t p, vec3_t grad )
{
	float sum = 0.0f;
	int i;
	VectorClear( grad );
	for( i = 0; i < s_woundCount; i++ )
	{
		const wound_sphere_t *s = &s_woundList[i];
		vec3_t d;
		float dist;
		VectorSubtract( s->center, p, d );
		dist = VectorLength( d );
		if( dist >= s->radius || dist < 1e-4f )
			continue;
		sum += s->strength * ( 1.0f - dist / s->radius );
		VectorMA( grad, s->strength / ( s->radius * dist ), d, grad );
	}
	if( sum >= 1.0f )
		VectorClear( grad );
}

// record one output vertex: the wound is a real crater, so store how far the surface sinks
// along its normal and how the normal tilts into the hole (as edge coefficients, so it
// follows the triangle as it deforms)
static void R_StudioWoundRecord( const woundvert_t *v )
{
	woundcache_t *c = s_woundTri.out;
	woundcv_t *o;
	int k;
	if( c->count == c->cap )
	{
		c->cap = c->cap ? c->cap * 2 : 256;
		{ woundcv_t *grown = realloc( c->v, c->cap * sizeof( woundcv_t )); if( !grown ) { c->cap = c->count; return; } c->v = grown; }
	}
	o = &c->v[c->count++];
	for( k = 0; k < 3; k++ )
	{
		o->vi[k] = s_woundTri.vi[k];
		o->li[k] = s_woundTri.li[k];
	}
	o->b1 = v->b1;
	o->b2 = v->b2;
	o->u = v->u;
	o->v = v->v;
	o->w = v->w;
	o->sink = 0.0f;
	o->maxdepth = s_woundLimit[o->vi[0]] * ( 1.0f - v->b1 - v->b2 ) + s_woundLimit[o->vi[1]] * v->b1 + s_woundLimit[o->vi[2]] * v->b2;
	o->ga = o->gb = 0.0f;
	if( v->w > 0.0f )
	{
		const float e = 0.02f;
		const float slope = ( R_StudioWoundSink( v->w + e ) - R_StudioWoundSink( v->w - e )) / ( 2.0f * e );
		vec3_t grad, e1, e2;
		float a11, a12, a22, r1, r2, det;
		o->sink = R_StudioWoundSink( v->w );
		R_StudioWoundGradient( v->p, grad );
		VectorMA( grad, -DotProduct( grad, v->n ), v->n, grad );
		VectorScale( grad, slope, grad );
		// grad ~= ga * e1 + gb * e2
		VectorSubtract( s_woundTri.p[1], s_woundTri.p[0], e1 );
		VectorSubtract( s_woundTri.p[2], s_woundTri.p[0], e2 );
		a11 = DotProduct( e1, e1 );
		a12 = DotProduct( e1, e2 );
		a22 = DotProduct( e2, e2 );
		r1 = DotProduct( e1, grad );
		r2 = DotProduct( e2, grad );
		det = a11 * a22 - a12 * a12;
		if( fabsf( det ) > 1e-8f )
		{
			o->ga = ( r1 * a22 - r2 * a12 ) / det;
			o->gb = ( r2 * a11 - r1 * a12 ) / det;
		}
	}
}

static void R_StudioWoundTriangle( const woundvert_t *a, const woundvert_t *b, const woundvert_t *c,
	int depth, float tess2 )
{
	const woundvert_t *v[3] = { a, b, c };
	woundvert_t m[3], g;
	qboolean cut[3];
	int i, count = 0;

	for( i = 0; i < 3; i++ )
	{
		cut[i] = depth < 12 && R_StudioWoundSplitsEdge( v[i], v[( i + 1 ) % 3], tess2 );
		if( !cut[i] ) continue;
		R_StudioWoundMid( v[i], v[( i + 1 ) % 3], &m[i] );
		count++;
	}

	if( count == 3 )
	{
		R_StudioWoundTriangle( a, &m[0], &m[2], depth + 1, tess2 );
		R_StudioWoundTriangle( &m[0], b, &m[1], depth + 1, tess2 );
		R_StudioWoundTriangle( &m[2], &m[1], c, depth + 1, tess2 );
		R_StudioWoundTriangle( &m[0], &m[1], &m[2], depth + 1, tess2 );
		return;
	}
	if( count == 2 )
	{
		// k: the corner between the two split edges
		const int k = cut[0] && cut[1] ? 1 : cut[1] ? 2 : 0;
		const int n = ( k + 1 ) % 3, p = ( k + 2 ) % 3;	// edge k leaves k, edge p arrives there
		R_StudioWoundTriangle( v[k], &m[k], &m[p], depth + 1, tess2 );
		R_StudioWoundTriangle( &m[k], v[n], &m[p], depth + 1, tess2 );
		R_StudioWoundTriangle( &m[p], v[n], v[p], depth + 1, tess2 );
		return;
	}
	if( count == 1 )
	{
		const int k = cut[0] ? 0 : cut[1] ? 1 : 2;
		R_StudioWoundTriangle( v[k], &m[k], v[( k + 2 ) % 3], depth + 1, tess2 );
		R_StudioWoundTriangle( &m[k], v[( k + 1 ) % 3], v[( k + 2 ) % 3], depth + 1, tess2 );
		return;
	}

	// a wound in the middle that reaches no edge
	if( depth < 12 && a->w <= 0.0f && b->w <= 0.0f && c->w <= 0.0f && R_StudioWoundNear( a, b, c ) &&
		Q_max( Q_max( VectorDistance2( a->p, b->p ), VectorDistance2( b->p, c->p )), VectorDistance2( c->p, a->p )) > tess2 )
	{
		for( i = 0; i < 3; i++ )
		{
			g.p[i] = ( a->p[i] + b->p[i] + c->p[i] ) * ( 1.0f / 3.0f );
			g.n[i] = a->n[i] + b->n[i] + c->n[i];
		}
		VectorNormalize( g.n );
		g.u = ( a->u + b->u + c->u ) * ( 1.0f / 3.0f );
		g.v = ( a->v + b->v + c->v ) * ( 1.0f / 3.0f );
		g.b1 = ( a->b1 + b->b1 + c->b1 ) * ( 1.0f / 3.0f );
		g.b2 = ( a->b2 + b->b2 + c->b2 ) * ( 1.0f / 3.0f );
		g.w = R_StudioWoundAmount( g.p );
		if( g.w > 0.0f )
		{
			R_StudioWoundTriangle( a, b, &g, depth + 1, tess2 );
			R_StudioWoundTriangle( b, c, &g, depth + 1, tess2 );
			R_StudioWoundTriangle( c, a, &g, depth + 1, tess2 );
			return;
		}
	}
	R_StudioWoundRecord( a );
	R_StudioWoundRecord( b );
	R_StudioWoundRecord( c );
}

typedef struct
{
	short	vi, li;
	float	u, v;
} woundcorner_t;

static void R_StudioWoundCorner( const short *cmd, float s, float t, qboolean floatUV, woundcorner_t *out )
{
	out->vi = cmd[0];
	out->li = cmd[1];
	if( floatUV )
	{
		out->u = HalfToFloat( cmd[2] );
		out->v = HalfToFloat( cmd[3] );
	}
	else
	{
		out->u = cmd[2] * s;
		out->v = cmd[3] * t;
	}
}

static void R_StudioWoundBuildTriangle( const woundcorner_t *a, const woundcorner_t *b, const woundcorner_t *c, float tess2 )
{
	const woundcorner_t *corner[3] = { a, b, c };
	woundvert_t v[3];
	int k;
	for( k = 0; k < 3; k++ )
	{
		s_woundTri.vi[k] = corner[k]->vi;
		s_woundTri.li[k] = corner[k]->li;
		VectorCopy( g_studio.verts[corner[k]->vi], s_woundTri.p[k] );
		VectorCopy( g_studio.verts[corner[k]->vi], v[k].p );
		VectorCopy( g_studio.norms[corner[k]->vi], v[k].n );
		v[k].u = corner[k]->u;
		v[k].v = corner[k]->v;
		v[k].w = R_StudioWoundAmount( v[k].p );
		v[k].b1 = k == 1 ? 1.0f : 0.0f;
		v[k].b2 = k == 2 ? 1.0f : 0.0f;
	}
	R_StudioWoundTriangle( &v[0], &v[1], &v[2], 0, tess2 );
}

// keep only the wounds whose sphere touches this mesh's bounds; false when none do, so
// the mesh takes the plain path
static qboolean R_StudioWoundsForMesh( const short *ptricmds )
{
	vec3_t mins = { 1e9f, 1e9f, 1e9f }, maxs = { -1e9f, -1e9f, -1e9f };
	const short *cmd = ptricmds;
	int i, k;
	while(( i = *( cmd++ )))
	{
		if( i < 0 )
			i = -i;
		for( ; i > 0; i--, cmd += 4 )
		{
			const float *v = g_studio.verts[cmd[0]];
			for( k = 0; k < 3; k++ )
			{
				mins[k] = Q_min( mins[k], v[k] );
				maxs[k] = Q_max( maxs[k], v[k] );
			}
		}
	}
	s_woundCount = 0;
	s_woundMask = 0;
	for( i = 0; i < g_studio.numwounds; i++ )
	{
		const wound_sphere_t *w = &g_studio.wounds[i];
		float d2 = 0.0f;
		for( k = 0; k < 3; k++ )
		{
			const float e = w->center[k] < mins[k] ? mins[k] - w->center[k] : w->center[k] > maxs[k] ? w->center[k] - maxs[k] : 0.0f;
			d2 += e * e;
		}
		if( d2 < w->radius * w->radius )
		{
			s_woundList[s_woundCount++] = *w;
			s_woundMask |= 1ull << ( i & 63 );
		}
	}
	return s_woundCount > 0;
}

// the cache entry for this mesh, rebuilt when the wounds or the detail level changed
static woundcache_t *R_StudioWoundCache( const short *ptricmds, float s, float t, qboolean floatUV, int lod, float tess )
{
	cl_entity_t *e = RI.currententity;
	const int revision = R_WoundsRevision( e );
	woundcache_t *c = NULL, *oldest = &s_woundCache[0];
	int i;

	for( i = 0; i < WOUND_CACHE; i++ )
	{
		woundcache_t *x = &s_woundCache[i];
		if( x->entity == e->index && x->model == e->model && x->mesh == ptricmds )
		{
			c = x;
			break;
		}
		if( x->frame < oldest->frame )
			oldest = x;
	}
	if( c && c->revision == revision && c->mask == s_woundMask && c->lod == lod && c->tess == tess )
	{
		c->frame = s_woundCacheFrame;
		return c;
	}
	if( !c )
		c = oldest;

	c->entity = e->index;
	c->model = e->model;
	c->mesh = ptricmds;
	c->revision = revision;
	c->mask = s_woundMask;
	c->lod = lod;
	c->tess = tess;
	c->frame = s_woundCacheFrame;
	c->count = 0;
	s_woundTri.out = c;
	{
		const float tess2 = tess * tess;
		const short *cmd = ptricmds;
		while(( i = *( cmd++ )))
		{
			const qboolean fan = i < 0;
			woundcorner_t first, prev, cur;
			int k;
			if( i < 0 )
				i = -i;
			for( k = 0; k < i; k++, cmd += 4 )
			{
				woundcorner_t v;
				R_StudioWoundCorner( cmd, s, t, floatUV, &v );
				if( k == 0 )
					first = v;
				else if( k >= 2 )
				{
					// strips and fans as a triangle list with the winding the generic path uses
					if( fan )
						R_StudioWoundBuildTriangle( &first, &cur, &v, tess2 );
					else if( k & 1 )
						R_StudioWoundBuildTriangle( &cur, &prev, &v, tess2 );
					else
						R_StudioWoundBuildTriangle( &prev, &cur, &v, tess2 );
				}
				prev = cur;
				cur = v;
				if( k == 0 )
					prev = cur;
			}
		}
	}
	return c;
}

void R_StudioWoundsShutdown( void )
{
	int i;
	for( i = 0; i < WOUND_CACHE; i++ )
		if( s_woundCache[i].v )
			free( s_woundCache[i].v );
	memset( s_woundCache, 0, sizeof( s_woundCache ));
	R_StillForget();
}

static void R_StudioDrawWoundMesh( short *ptricmds, float s, float t, qboolean floatUV )
{
	// subdivision detail falls off with distance: a wound edge 1.5 units long is sub-pixel
	// past a few hundred units
	const float dist = VectorDistance( RI.vieworg, RI.currententity->origin );
	const int lod = dist < 120.0f ? 0 : dist < 240.0f ? 1 : dist < 480.0f ? 2 : 3;
	const float tess = R_WoundsTessEdge() * (float)( 1 << lod );
	const float tile = R_WoundsTile();
	const float depth = R_WoundsDepth();
	const woundcache_t *c;
	int i;

	s_woundCacheFrame = tr.realframecount;
	c = R_StudioWoundCache( ptricmds, s, t, floatUV, lod, tess );
	if( r_prof_on )
		R_ProfCount( PROFC_WOUNDVERTS, c->count );

	if( R_StudioBulkEnabled( ))
	{
		const int n = c->count - c->count % 3;
		if( n > 0 && R_StudioBulkReserve( n, n, true ))
		{
			for( i = 0; i < n; i++ )
			{
				const woundcv_t *o = &c->v[i];
				const float *p0 = g_studio.verts[o->vi[0]], *p1 = g_studio.verts[o->vi[1]], *p2 = g_studio.verts[o->vi[2]];
				const float *n0 = g_studio.norms[o->vi[0]], *n1 = g_studio.norms[o->vi[1]], *n2 = g_studio.norms[o->vi[2]];
				const float *l0 = g_studio.lightvalues[o->li[0]], *l1 = g_studio.lightvalues[o->li[1]], *l2 = g_studio.lightvalues[o->li[2]];
				const float b0 = 1.0f - o->b1 - o->b2;
				RgPrimitiveVertex *out = &s_bulkVerts[i];
				vec3_t e1, e2, nn;
				int k;
				memset( out, 0, sizeof( *out ));
				for( k = 0; k < 3; k++ )
				{
					e1[k] = p1[k] - p0[k];
					e2[k] = p2[k] - p0[k];
					out->position[k] = p0[k] + o->b1 * e1[k] + o->b2 * e2[k];
					nn[k] = b0 * n0[k] + o->b1 * n1[k] + o->b2 * n2[k];
				}
				VectorNormalize( nn );
				if( depth > 0.0f && o->w > 0.0f )
				{
					const float deep = Q_min( depth, o->maxdepth );
					vec3_t dir;
					for( k = 0; k < 3; k++ )
						dir[k] = b0 * s_woundDirs[o->vi[0]][k] + o->b1 * s_woundDirs[o->vi[1]][k] + o->b2 * s_woundDirs[o->vi[2]][k];
					VectorNormalize( dir );
					VectorMA( out->position, -deep * o->sink, dir, out->position );
					for( k = 0; k < 3; k++ )
						nn[k] += deep * ( o->ga * e1[k] + o->gb * e2[k] );
					VectorNormalize( nn );
				}
				VectorCopy( nn, out->normal );
				out->tangent[2] = 1.0f;
				out->texCoord[0] = o->u;
				out->texCoord[1] = o->v;
				out->color = R_PackColorF( b0 * l0[0] + o->b1 * l1[0] + o->b2 * l2[0],
					b0 * l0[1] + o->b1 * l1[1] + o->b2 * l2[1],
					b0 * l0[2] + o->b1 * l1[2] + o->b2 * l2[2], o->w );
				s_bulkLayer1[i].data[0] = o->u * tile;
				s_bulkLayer1[i].data[1] = o->v * tile;
				// RTGL1's counter-clockwise triangle-list order
				s_bulkIdx[i] = ( i / 3 ) * 3 + 2 - i % 3;
			}
			if( s_stillMesh >= 0 ) R_StillRecord( s_stillMesh, s_bulkVerts, n, s_bulkIdx, n, s_bulkLayer1 );
			RT_ImScratchTriangles( s_bulkVerts, n, s_bulkIdx, n, s_bulkLayer1 );
		}
		rt_state.curStudioGlend++;
		return;
	}

	pglBegin( GL_TRIANGLES );
	for( i = 0; i < c->count - c->count % 3; i++ )
	{
		const woundcv_t *o = &c->v[i];
		const float *p0 = g_studio.verts[o->vi[0]], *p1 = g_studio.verts[o->vi[1]], *p2 = g_studio.verts[o->vi[2]];
		const float *n0 = g_studio.norms[o->vi[0]], *n1 = g_studio.norms[o->vi[1]], *n2 = g_studio.norms[o->vi[2]];
		const float *l0 = g_studio.lightvalues[o->li[0]], *l1 = g_studio.lightvalues[o->li[1]], *l2 = g_studio.lightvalues[o->li[2]];
		const float b0 = 1.0f - o->b1 - o->b2;
		vec3_t p, n, e1, e2;
		int k;
		for( k = 0; k < 3; k++ )
		{
			e1[k] = p1[k] - p0[k];
			e2[k] = p2[k] - p0[k];
			p[k] = p0[k] + o->b1 * e1[k] + o->b2 * e2[k];
			n[k] = b0 * n0[k] + o->b1 * n1[k] + o->b2 * n2[k];
		}
		VectorNormalize( n );
		if( depth > 0.0f && o->w > 0.0f )
		{
			const float deep = Q_min( depth, o->maxdepth );
			vec3_t dir;
			for( k = 0; k < 3; k++ )
				dir[k] = b0 * s_woundDirs[o->vi[0]][k] + o->b1 * s_woundDirs[o->vi[1]][k] + o->b2 * s_woundDirs[o->vi[2]][k];
			VectorNormalize( dir );
			VectorMA( p, -deep * o->sink, dir, p );
			for( k = 0; k < 3; k++ )
				n[k] += deep * ( o->ga * e1[k] + o->gb * e2[k] );
			VectorNormalize( n );
		}
		pglColor4f( b0 * l0[0] + o->b1 * l1[0] + o->b2 * l2[0],
			b0 * l0[1] + o->b1 * l1[1] + o->b2 * l2[1],
			b0 * l0[2] + o->b1 * l1[2] + o->b2 * l2[2], o->w );
		pglNormal3fv( n );
		pglTexCoord2f( o->u, o->v );
		RT_ImScratchTexCoordLayer1( o->u * tile, o->v * tile );
		pglVertex3fv( p );
	}
	pglEnd();
	rt_state.curStudioGlend++;
}

// Moller-Trumbore, both faces
static float R_StudioWoundRayTriangle( const vec3_t o, const vec3_t d, const float *a, const float *b, const float *c )
{
	vec3_t e1, e2, p, q, tv;
	float det, inv, u, v, dist;
	VectorSubtract( b, a, e1 );
	VectorSubtract( c, a, e2 );
	CrossProduct( d, e2, p );
	det = DotProduct( e1, p );
	if( fabsf( det ) < 1e-7f )
		return -1.0f;
	inv = 1.0f / det;
	VectorSubtract( o, a, tv );
	u = DotProduct( tv, p ) * inv;
	if( u < 0.0f || u > 1.0f )
		return -1.0f;
	CrossProduct( tv, e1, q );
	v = DotProduct( d, q ) * inv;
	if( v < 0.0f || u + v > 1.0f )
		return -1.0f;
	dist = DotProduct( e2, q ) * inv;
	return dist;
}

static int R_StudioWoundVertexBone( int vert, const byte *pvertbone, const mstudioboneweight_t *pweights )
{
	if( pweights )
	{
		int k, best = 0;
		for( k = 1; k < MAXSTUDIOBONEWEIGHTS; k++ )
			if( pweights[vert].bone[k] >= 0 && pweights[vert].weight[k] > pweights[vert].weight[best] )
				best = k;
		return pweights[vert].bone[best] >= 0 ? pweights[vert].bone[best] : pvertbone[vert];
	}
	return pvertbone[vert];
}

// place the hits that are waiting for this model on the skinned mesh of this submodel
static void R_StudioWoundRays( const byte *pvertbone, const mstudioboneweight_t *pweights )
{
	mstudiomesh_t *pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex);
	int index;

	for( index = 0; index < g_studio.numpendingwounds; index++ )
	{
		vec3_t origin, dir, hit, local;
		float maxDist, best = 1e9f, miss = 1e9f;
		int bestVert = -1, missVert = -1, j, i;

		if( !R_WoundsPendingRay( RI.currententity, index, origin, dir, &maxDist ))
			continue;

		for( j = 0; j < m_pSubModel->nummesh; j++ )
		{
			short *cmd = (short *)((byte *)m_pStudioHeader + pmesh[j].triindex);
			while(( i = *( cmd++ )))
			{
				const qboolean fan = i < 0;
				int k, v0 = -1, va = -1, vb = -1;
				if( i < 0 )
					i = -i;
				for( k = 0; k < i; k++, cmd += 4 )
				{
					const int vc = cmd[0];
					if( k == 0 )
						v0 = vc;
					if( k >= 2 )
					{
						const int ta = fan ? v0 : va, tb = vb;
						const float dist = R_StudioWoundRayTriangle( origin, dir, g_studio.verts[ta], g_studio.verts[tb], g_studio.verts[vc] );
						if( dist >= 0.0f && dist <= maxDist && dist < best )
						{
							best = dist;
							bestVert = vc;
						}
					}
					va = vb;
					vb = vc;
				}
			}
		}

		if( bestVert >= 0 )
		{
			const int bone = R_StudioWoundVertexBone( bestVert, pvertbone, pweights );
			VectorMA( origin, best, dir, hit );
			Matrix3x4_VectorITransform( g_studio.bonestransform[bone], hit, local );
			R_WoundsOffer( RI.currententity, index, best, 0.0f, bone, local );
			continue;
		}

		// the ray passed the mesh (the monster moved since the shot): nearest vertex to it
		for( i = 0; i < m_pSubModel->numverts; i++ )
		{
			vec3_t rel, closest;
			float along, d;
			VectorSubtract( g_studio.verts[i], origin, rel );
			along = bound( 0.0f, DotProduct( rel, dir ), maxDist );
			VectorMA( origin, along, dir, closest );
			d = VectorDistance( closest, g_studio.verts[i] );
			if( d < miss )
			{
				miss = d;
				missVert = i;
			}
		}
		if( missVert >= 0 )
		{
			const int bone = R_StudioWoundVertexBone( missVert, pvertbone, pweights );
			Matrix3x4_VectorITransform( g_studio.bonestransform[bone], g_studio.verts[missVert], local );
			R_WoundsOffer( RI.currententity, index, 1e9f, miss, bone, local );
		}
	}
}

// Everything that the vertices of this submodel depend on, as a number. 0: it depends on more, on the viewer or lights around it
static uint64_t R_StudioStillKey( const mstudiotexture_t *ptexture, const short *pskinref, const byte *upperBoneMask )
{
	const cl_entity_t		*e = RI.currententity;
	const mstudiomesh_t		*pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex);
	const size_t		bones = m_pStudioHeader->numbones * sizeof( matrix3x4 );
	uint64_t			hash = 1469598103934665603ull;
	int			i;
	struct
	{
		const void	*header, *model;
		int		skin, rendermode, renderfx, renderamt, flags, normals;
		float		blend, light[8];
		byte		color[4];
	} key;

	if( !RI.drawWorld || e == gEngfuncs.GetViewModel() || e->player || !R_StudioBulkEnabled() || r_shadows.value
		|| g_studio.numlocallights > 0 || g_studio.numpendingwounds > 0 || e->curstate.renderfx == kRenderFxGlowShell ) return 0;
	for( i = 0; i < m_pSubModel->nummesh; i++ )
		if( FBitSet( ptexture[pskinref[pmesh[i].skinref]].flags | g_nForceFaceFlags, STUDIO_NF_CHROME )
			|| R_IsLiquidTexture( ptexture[pskinref[pmesh[i].skinref]].name )) return 0;

	memset( &key, 0, sizeof( key ));
	key.header = m_pStudioHeader;
	key.model = RI.currentmodel;
	key.skin = e->curstate.skin;
	key.rendermode = e->curstate.rendermode;
	key.renderfx = e->curstate.renderfx;
	key.renderamt = e->curstate.renderamt;
	key.flags = g_nForceFaceFlags;
	key.normals = RT_CVAR_TO_BOOL( rt_norms_studio );
	key.blend = tr.blend;
	key.light[0] = g_studio.ambientlight;
	key.light[1] = g_studio.shadelight;
	VectorCopy( g_studio.lightvec, key.light + 2 );
	VectorCopy( g_studio.lightcolor, key.light + 5 );
	memcpy( key.color, &e->curstate.rendercolor, 3 );
	hash = R_StillHash( hash, &key, sizeof( key ));
	hash = R_StillHash( hash, g_studio.bonestransform, bones );
	if( FBitSet( m_pStudioHeader->flags, STUDIO_HAS_BONEWEIGHTS )) hash = R_StillHash( hash, g_studio.worldtransform, bones );
	if( s_bisectActive ) hash = R_StillHash( hash, upperBoneMask, m_pStudioHeader->numbones );
	if( g_studio.numwounds > 0 )
	{
		const float	dist = VectorDistance( RI.vieworg, e->origin );
		const float	wounds[5] = { dist < 120.0f ? 0 : dist < 240.0f ? 1 : dist < 480.0f ? 2 : 3, R_WoundsTessEdge(), R_WoundsTile(), R_WoundsDepth(),
				R_WoundsTextureName() != NULL };
		const int		revision = R_WoundsRevision( RI.currententity );

		hash = R_StillHash( hash, wounds, sizeof( wounds ));
		hash = R_StillHash( hash, &revision, sizeof( revision ));
		hash = R_StillHash( hash, g_studio.wounds, g_studio.numwounds * sizeof( g_studio.wounds[0] ));
	}
	return hash ? hash : 1;
}
#endif // XASH_RAYTRACING

/*
===============
R_StudioDrawPoints

===============
*/
static void R_StudioDrawPoints( void )
{
	int		i, j, k, m_skinnum;
	float		shellscale = 0.0f;
	qboolean		need_sort = false;
	byte		*pvertbone;
	byte		*pnormbone;
	vec3_t		*pstudioverts;
	vec3_t		*pstudionorms;
	mstudiotexture_t	*ptexture;
	mstudiomesh_t	*pmesh;
	short		*pskinref;
	float		lv_tmp;
#if XASH_RAYTRACING
	still_state_t	still = STILL_NOT;
	uint64_t		stillKey;
#endif

	if( !m_pStudioHeader ) return;
	PROF_BEGIN( skinStart );


	g_studio.numverts = g_studio.numelems = 0;

	// safety bounding the skinnum
	m_skinnum = bound( 0, RI.currententity->curstate.skin, ( m_pStudioHeader->numskinfamilies - 1 ));
	ptexture = (mstudiotexture_t *)((byte *)m_pStudioHeader + m_pStudioHeader->textureindex);
	pvertbone = ((byte *)m_pStudioHeader + m_pSubModel->vertinfoindex);
	pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex);
	pskinref = (short *)((byte *)m_pStudioHeader + m_pStudioHeader->skinindex);
	if( m_skinnum != 0 ) pskinref += (m_skinnum * m_pStudioHeader->numskinref);
	{
		byte upperBoneMask[MAXSTUDIOBONES];
		const mstudioboneweight_t *pvertweights = ( FBitSet( m_pStudioHeader->flags, STUDIO_HAS_BONEWEIGHTS ) && m_pSubModel->blendvertinfoindex != 0 )
			? (const mstudioboneweight_t *)((byte *)m_pStudioHeader + m_pSubModel->blendvertinfoindex) : NULL;
		s_bisectActive = R_RagdollBisectMask( RI.currententity, m_pStudioHeader, upperBoneMask ) ? true : false;
		if( s_bisectActive )
		{
			for( i = 0; i < m_pSubModel->numverts; i++ )
			{
				const int bone = R_StudioWoundVertexBone( i, pvertbone, pvertweights );
				s_bisectVertUpper[i] = ( bone >= 0 && bone < m_pStudioHeader->numbones ) ? upperBoneMask[bone] : 0;
			}
		}
#if XASH_RAYTRACING
		stillKey = R_StudioStillKey( ptexture, pskinref, upperBoneMask );
		still = R_StillBegin( RI.currententity->index, m_pSubModel, stillKey );
#endif
	}
#if XASH_RAYTRACING
	if( still == STILL_SHOW )
	{
		for( j = 0; j < m_pSubModel->nummesh; j++ )
		{
			g_studio.meshes[j].flags = ptexture[pskinref[pmesh[j].skinref]].flags | g_nForceFaceFlags;
			g_studio.meshes[j].mesh = &pmesh[j];
			if( FBitSet( g_studio.meshes[j].flags, STUDIO_NF_MASKED|STUDIO_NF_ADDITIVE )) need_sort = true;
		}
		if( r_studio_sort_textures->value && need_sort )
			qsort( g_studio.meshes, m_pSubModel->nummesh, sizeof( sortedmesh_t ), R_StudioMeshCompare );
		pstudionorms = (vec3_t *)((byte *)m_pStudioHeader + m_pSubModel->normindex);
		goto meshes;
	}
#endif
	pnormbone = ((byte *)m_pStudioHeader + m_pSubModel->norminfoindex);

	pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex);
	pstudioverts = (vec3_t *)((byte *)m_pStudioHeader + m_pSubModel->vertindex);
	pstudionorms = (vec3_t *)((byte *)m_pStudioHeader + m_pSubModel->normindex);

	if( FBitSet( m_pStudioHeader->flags, STUDIO_HAS_BONEWEIGHTS ) && m_pSubModel->blendvertinfoindex != 0 && m_pSubModel->blendnorminfoindex != 0 )
	{
		mstudioboneweight_t	*pvertweight = (mstudioboneweight_t *)((byte *)m_pStudioHeader + m_pSubModel->blendvertinfoindex);
		mstudioboneweight_t	*pnormweight = (mstudioboneweight_t *)((byte *)m_pStudioHeader + m_pSubModel->blendnorminfoindex);
		matrix3x4		skinMat;

		for( i = 0; i < m_pSubModel->numverts; i++ )
		{
			R_StudioComputeSkinMatrix( &pvertweight[i], skinMat );
			Matrix3x4_VectorTransform( skinMat, pstudioverts[i], g_studio.verts[i] );
			R_LightStrength( pvertbone[i], pstudioverts[i], g_studio.lightpos[i] );
		}

		for( i = 0; i < m_pSubModel->numnorms; i++ )
		{
			R_StudioComputeSkinMatrix( &pnormweight[i], skinMat );
			Matrix3x4_VectorRotate( skinMat, pstudionorms[i], g_studio.norms[i] );
		}
	}
	else
	{
		for( i = 0; i < m_pSubModel->numverts; i++ )
		{
			Matrix3x4_VectorTransform( g_studio.bonestransform[pvertbone[i]], pstudioverts[i], g_studio.verts[i] );
			R_LightStrength( pvertbone[i], pstudioverts[i], g_studio.lightpos[i] );
		}
	}

#if XASH_RAYTRACING
	{
		float scale = R_StudioViewmodelScale();
		if( scale != 1.0f )
		{
			for( i = 0; i < m_pSubModel->numverts; i++ )
				R_StudioScaleViewmodelPoint( g_studio.verts[i], scale );
		}
	}

	if( g_studio.numwounds > 0 )
	{
		const vec3_t *sinks = Skel_SinkVectors( m_pStudioHeader, m_pSubModel );
		const mstudioboneweight_t *pweights = (const mstudioboneweight_t *)((byte *)m_pStudioHeader + m_pSubModel->blendvertinfoindex );
		matrix3x4 skinMat;

		s_woundDirs = sinks ? s_woundDir : g_studio.norms;
		for( i = 0; i < m_pSubModel->numverts; i++ )
		{
			s_woundLimit[i] = sinks ? VectorLength( sinks[i] ) : 1000.0f;
			if( !sinks ) continue;
			R_StudioComputeSkinMatrix( &pweights[i], skinMat );
			Matrix3x4_VectorRotate( skinMat, sinks[i], s_woundDir[i] );
			VectorNormalize( s_woundDir[i] );
		}
	}

	if( g_studio.numpendingwounds > 0 )
	{
		const mstudioboneweight_t *pweights =
			FBitSet( m_pStudioHeader->flags, STUDIO_HAS_BONEWEIGHTS ) && m_pSubModel->blendvertinfoindex != 0
				? (const mstudioboneweight_t *)((byte *)m_pStudioHeader + m_pSubModel->blendvertinfoindex)
				: NULL;
		{
			PROF_BEGIN( raysStart );
			R_StudioWoundRays( pvertbone, pweights );
			PROF_END( PROF_WOUNDRAYS, raysStart );
		}
	}
#endif

	// generate shared normals for properly scaling glowing shell
	if( RI.currententity->curstate.renderfx == kRenderFxGlowShell )
	{
		float factor = (1.0f / 128.0f);
		shellscale = Q_max( factor, RI.currententity->curstate.renderamt * factor );
		R_StudioBuildNormalTable();
#if !XASH_RAYTRACING
		R_StudioGenerateNormals();
#else
        if( !RT_CVAR_TO_BOOL( rt_norms_studio ) )
        {
            R_StudioGenerateNormals();
        }
#endif
	}

#if XASH_RAYTRACING
    // modern models bring one authored normal for each vertex
    if( RT_CVAR_TO_BOOL( rt_norms_studio ) && !Skel_FromStudio( m_pStudioHeader ) )
    {
        R_StudioGenerateNormals();
    }
#endif

	qboolean teslaViewmodel = RI.currententity == gEngfuncs.GetViewModel() &&
		RI.currententity->model &&
		!Q_stricmp( RI.currententity->model->name, "models/weapons/view/v_tesla.mdl" );

	for( j = k = 0; j < m_pSubModel->nummesh; j++ )
	{
		g_nFaceFlags = ptexture[pskinref[pmesh[j].skinref]].flags | g_nForceFaceFlags;

		// fill in sortedmesh info
		g_studio.meshes[j].flags = g_nFaceFlags;
		g_studio.meshes[j].mesh = &pmesh[j];

		if( FBitSet( g_nFaceFlags, STUDIO_NF_MASKED|STUDIO_NF_ADDITIVE ))
			need_sort = true;

		if( RI.currententity->curstate.rendermode == kRenderTransAdd )
		{
			for( i = 0; i < pmesh[j].numnorms; i++, k++, pstudionorms++, pnormbone++ )
			{
				if( FBitSet( g_nFaceFlags, STUDIO_NF_CHROME ))
					R_StudioSetupChrome( g_studio.chrome[k], *pnormbone, (float *)pstudionorms );
				VectorSet( g_studio.lightvalues[k], tr.blend, tr.blend, tr.blend );
			}
		}
		else
		{
			for( i = 0; i < pmesh[j].numnorms; i++, k++, pstudionorms++, pnormbone++ )
			{
				if( FBitSet( g_nFaceFlags, STUDIO_NF_CHROME ))
					R_StudioSetupChrome( g_studio.chrome[k], *pnormbone, (float *)pstudionorms );

				// Additive studio layers are authored as self-lit effects. Bypass both
				// scalar shading and the sampled model-light color; either one can turn
				// the Tesla's glow meshes black in a dark scene.
				if( teslaViewmodel && FBitSet( g_nFaceFlags, STUDIO_NF_ADDITIVE ))
				{
					VectorSet( g_studio.lightvalues[k], 1.0f, 1.0f, 1.0f );
				}
				else
				{
					if( FBitSet( m_pStudioHeader->flags, STUDIO_HAS_BONEWEIGHTS ))
						R_StudioLighting( &lv_tmp, -1, g_nFaceFlags, g_studio.norms[k] );
					else R_StudioLighting( &lv_tmp, *pnormbone, g_nFaceFlags, (float *)pstudionorms );
					VectorScale( g_studio.lightcolor, lv_tmp, g_studio.lightvalues[k] );
				}
			}
		}
	}

	if( ( r_studio_sort_textures->value || teslaViewmodel ) && need_sort )
	{
		// resort opaque and translucent meshes draw order
		qsort( g_studio.meshes, m_pSubModel->nummesh, sizeof( sortedmesh_t ), R_StudioMeshCompare );
	}

	// NOTE: rewind normals at start
	pstudionorms = (vec3_t *)((byte *)m_pStudioHeader + m_pSubModel->normindex);
#if XASH_RAYTRACING
meshes:
#endif
	PROF_END( PROF_SKIN, skinStart );
	PROF_BEGIN( meshesStart );

	for( j = 0; j < m_pSubModel->nummesh; j++ )
	{
		float	oldblend = tr.blend;
		uint startArrayVerts = g_studio.numverts;
		uint startArrayElems = g_studio.numelems;
		short	*ptricmds;
		float	s, t;
#if XASH_RAYTRACING
		qboolean oldRasterized = rt_state.curIsRasterized;
#endif

		pmesh = g_studio.meshes[j].mesh;
		ptricmds = (short *)((byte *)m_pStudioHeader + pmesh->triindex);

		g_nFaceFlags = ptexture[pskinref[pmesh->skinref]].flags | g_nForceFaceFlags;

		s = 1.0f / (float)ptexture[pskinref[pmesh->skinref]].width;
		t = 1.0f / (float)ptexture[pskinref[pmesh->skinref]].height;

		if( FBitSet( g_nFaceFlags, STUDIO_NF_MASKED ))
		{
			pglEnable( GL_ALPHA_TEST );
			pglAlphaFunc( GL_GREATER, 0.5f );
			pglDepthMask( GL_TRUE );
			if( R_ModelOpaque( RI.currententity->curstate.rendermode ))
				tr.blend = 1.0f;
		}
		else if( FBitSet( g_nFaceFlags, STUDIO_NF_ADDITIVE ))
		{
			if( R_ModelOpaque( RI.currententity->curstate.rendermode ))
			{
				pglBlendFunc( GL_ONE, GL_ONE );
				pglDepthMask( GL_FALSE );
				pglEnable( GL_BLEND );
				R_AllowFog( false );
			}
			else pglBlendFunc( GL_SRC_ALPHA, GL_ONE );
		}

		R_StudioSetupSkin( m_pStudioHeader, pskinref[pmesh->skinref] );

#if XASH_RAYTRACING
        assert( m_pStudioHeader->bodypartindex % _Alignof( mstudiobodyparts_t ) == 0 );
        assert( m_pBodyPart->modelindex % _Alignof( mstudiomodel_t ) == 0 );
        void* bodypartbase = ( byte* )m_pStudioHeader + m_pStudioHeader->bodypartindex;
        void* modelbase    = ( byte* )m_pStudioHeader + m_pBodyPart->modelindex;
		
        rt_state.curStudioBodyPart =
            ( int )( m_pBodyPart - ( mstudiobodyparts_t* )bodypartbase );
        rt_state.curStudioSubmodel = ( int )( m_pSubModel - ( mstudiomodel_t* )modelbase );
        rt_state.curStudioMesh     = j;
        rt_state.curStudioGlend    = 0;

		// Keep the Tesla's opaque shell in the normal studio path so it receives
		// ray-traced lighting. FlushBatch mirrors that shell into the private
		// viewmodel raster depth buffer without drawing its color; only the authored
		// additive effect cards are composited there.
		rt_state.curIsRasterized = oldRasterized ||
			( FBitSet( g_nFaceFlags, STUDIO_NF_ADDITIVE ) &&
			  !FBitSet( g_nFaceFlags, STUDIO_NF_MASKED ));
#endif

#if !XASH_RAYTRACING
		if( CVAR_TO_BOOL(r_studio_drawelements) )
		{
			if( FBitSet( g_nFaceFlags, STUDIO_NF_CHROME ))
				R_StudioBuildArrayChromeMesh( ptricmds, pstudionorms, s, t, shellscale );
			else if( FBitSet( g_nFaceFlags, STUDIO_NF_UV_COORDS ))
				R_StudioBuildArrayFloatMesh( ptricmds, pstudionorms );
			else R_StudioBuildArrayNormalMesh( ptricmds, pstudionorms, s, t );

			R_StudioDrawArrays( startArrayVerts, startArrayElems );
		}
		else
#endif
		{
#if XASH_RAYTRACING
			const qboolean wounded = still != STILL_SHOW && !s_bisectActive && g_studio.numwounds > 0 && shellscale == 0.0f &&
				!FBitSet( g_nFaceFlags, STUDIO_NF_CHROME | STUDIO_NF_ADDITIVE | STUDIO_NF_MASKED ) &&
				R_WoundsTextureName() != NULL && R_StudioWoundsForMesh( ptricmds );
			if( g_studio.numwounds > 0 && R_WoundsDebug( ))
			{
				static double s_next;
				if( gpGlobals->time > s_next || gpGlobals->time + 2.0 < s_next )
				{
					s_next = gpGlobals->time + 1.0;
					gEngfuncs.Con_Printf( "wound draw: entity %d spheres %d mesh %d flags %x shell %.2f tex %s -> %s\n",
						RI.currententity->index, g_studio.numwounds, j, g_nFaceFlags, shellscale,
						R_WoundsTextureName() ? R_WoundsTextureName() : "(none)", wounded ? "wound path" : "normal path" );
				}
			}
			s_stillMesh = still == STILL_RECORD ? (int)( pmesh - (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex )) : -1;
			if( still == STILL_SHOW )
			{
				const int	number = (int)( pmesh - (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex ));

				rt_state.curStudioWound = R_StillIsWound( number );
				R_StillDraw( number );
				rt_state.curStudioWound = false;
				rt_state.curStudioGlend++;
			}
			else if( wounded )
			{
				PROF_BEGIN( woundStart );
				rt_state.curStudioWound = true;
				R_StudioDrawWoundMesh( ptricmds, s, t, FBitSet( g_nFaceFlags, STUDIO_NF_UV_COORDS ));
				rt_state.curStudioWound = false;
				PROF_END( PROF_WOUNDMESH, woundStart );
				R_ProfCount( PROFC_WOUNDMESHES, 1 );
			}
			else if( R_IsLiquidTexture( ptexture[pskinref[pmesh->skinref]].name ))
				R_LiquidDraw( ptricmds, s, t, g_studio.verts, g_studio.norms );
			else
#endif
			if( FBitSet( g_nFaceFlags, STUDIO_NF_CHROME ))
				R_StudioDrawChromeMesh( ptricmds, pstudionorms, s, t, shellscale );
#if XASH_RAYTRACING
			else if( R_StudioBulkEnabled( ))
				R_StudioDrawMeshBulk( ptricmds, pstudionorms, s, t, FBitSet( g_nFaceFlags, STUDIO_NF_UV_COORDS ));
#endif
			else if( FBitSet( g_nFaceFlags, STUDIO_NF_UV_COORDS ))
				R_StudioDrawFloatMesh( ptricmds, pstudionorms );
			else R_StudioDrawNormalMesh( ptricmds, pstudionorms, s, t );
        }

#if XASH_RAYTRACING
        rt_state.curStudioBodyPart = -1;
        rt_state.curStudioSubmodel = -1;
        rt_state.curStudioMesh     = -1;
        rt_state.curStudioGlend    = -1;
		rt_state.curIsRasterized      = oldRasterized;
#endif

		if( FBitSet( g_nFaceFlags, STUDIO_NF_MASKED ))
		{
			pglAlphaFunc( GL_GREATER, DEFAULT_ALPHATEST );
			pglDisable( GL_ALPHA_TEST );
		}
		else if( FBitSet( g_nFaceFlags, STUDIO_NF_ADDITIVE ) && R_ModelOpaque( RI.currententity->curstate.rendermode ))
		{
			pglDepthMask( GL_TRUE );
			pglDisable( GL_BLEND );
			R_AllowFog( true );
		}

		r_stats.c_studio_polys += pmesh->numtris;
		tr.blend = oldblend;
	}
#if XASH_RAYTRACING
	s_stillMesh = -1;
	if( still != STILL_NOT ) R_StillEnd();
#endif
	PROF_END( PROF_MESHES, meshesStart );
}

/*
===============
R_StudioDrawHulls

===============
*/
static void R_StudioDrawHulls( void )
{
	float	alpha, lv;
	int	i, j;

	if( r_drawentities->value == 4 )
		alpha = 0.5f;
	else alpha = 1.0f;

	GL_Bind( XASH_TEXTURE0, tr.whiteTexture );
	pglTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );

	for( i = 0; i < m_pStudioHeader->numhitboxes; i++ )
	{
		mstudiobbox_t	*pbbox = (mstudiobbox_t *)((byte *)m_pStudioHeader + m_pStudioHeader->hitboxindex);
		vec3_t		tmp, p[8];

		for( j = 0; j < 8; j++ )
		{
			tmp[0] = (j & 1) ? pbbox[i].bbmin[0] : pbbox[i].bbmax[0];
			tmp[1] = (j & 2) ? pbbox[i].bbmin[1] : pbbox[i].bbmax[1];
			tmp[2] = (j & 4) ? pbbox[i].bbmin[2] : pbbox[i].bbmax[2];

			Matrix3x4_VectorTransform( g_studio.bonestransform[pbbox[i].bone], tmp, p[j] );
		}

		j = (pbbox[i].group % 8);

		TriBegin( TRI_QUADS );
		TriColor4f( hullcolor[j][0], hullcolor[j][1], hullcolor[j][2], alpha );

		for( j = 0; j < 6; j++ )
		{
			VectorClear( tmp );
			tmp[j % 3] = (j < 3) ? 1.0f : -1.0f;
			R_StudioLighting( &lv, pbbox[i].bone, 0, tmp );

			TriBrightness( lv );
			TriVertex3fv( p[boxpnt[j][0]] );
			TriVertex3fv( p[boxpnt[j][1]] );
			TriVertex3fv( p[boxpnt[j][2]] );
			TriVertex3fv( p[boxpnt[j][3]] );
		}
		TriEnd();
	}
}

/*
===============
R_StudioDrawAbsBBox

===============
*/
static void R_StudioDrawAbsBBox( void )
{
	vec3_t	p[8], tmp;
	float	lv;
	int	i;

	// looks ugly, skip
	if( RI.currententity == gEngfuncs.GetViewModel() )
		return;

	if( !R_StudioComputeBBox( p ))
		return;

	GL_Bind( XASH_TEXTURE0, tr.whiteTexture );
	TriColor4f( 0.5f, 0.5f, 1.0f, 0.5f );
	TriRenderMode( kRenderTransAdd );

	TriBegin( TRI_QUADS );
	for( i = 0; i < 6; i++ )
	{
		VectorClear( tmp );
		tmp[i % 3] = (i < 3) ? 1.0f : -1.0f;
		R_StudioLighting( &lv, -1, 0, tmp );

		TriBrightness( lv );
		TriVertex3fv( p[boxpnt[i][0]] );
		TriVertex3fv( p[boxpnt[i][1]] );
		TriVertex3fv( p[boxpnt[i][2]] );
		TriVertex3fv( p[boxpnt[i][3]] );
	}
	TriEnd();
	TriRenderMode( kRenderNormal );
}

/*
===============
R_StudioDrawBones

===============
*/
static void R_StudioDrawBones( void )
{
	mstudiobone_t	*pbones = (mstudiobone_t *) ((byte *)m_pStudioHeader + m_pStudioHeader->boneindex);
	vec3_t		point;
	int		i;

	pglDisable( GL_TEXTURE_2D );

	for( i = 0; i < m_pStudioHeader->numbones; i++ )
	{
		if( pbones[i].parent >= 0 )
		{
			pglPointSize( 3.0f );
			pglColor3f( 1, 0.7f, 0 );
			pglBegin( GL_LINES );

			Matrix3x4_OriginFromMatrix( g_studio.bonestransform[pbones[i].parent], point );
			pglVertex3fv( point );
			Matrix3x4_OriginFromMatrix( g_studio.bonestransform[i], point );
			pglVertex3fv( point );

			pglEnd();

			pglColor3f( 0, 0, 0.8f );
			pglBegin( GL_POINTS );
			if( pbones[pbones[i].parent].parent != -1 )
			{
				Matrix3x4_OriginFromMatrix( g_studio.bonestransform[pbones[i].parent], point );
				pglVertex3fv( point );
			}
			Matrix3x4_OriginFromMatrix( g_studio.bonestransform[i], point );
			pglVertex3fv( point );
			pglEnd();
		}
		else
		{
			// draw parent bone node
			pglPointSize( 5.0f );
			pglColor3f( 0.8f, 0, 0 );
			pglBegin( GL_POINTS );
			Matrix3x4_OriginFromMatrix( g_studio.bonestransform[i], point );
			pglVertex3fv( point );
			pglEnd();
		}
	}

	pglPointSize( 1.0f );
	pglEnable( GL_TEXTURE_2D );
}

static void R_StudioDrawAttachments( void )
{
	int	i;

	pglDisable( GL_TEXTURE_2D );
	pglDisable( GL_DEPTH_TEST );

	for( i = 0; i < m_pStudioHeader->numattachments; i++ )
	{
		mstudioattachment_t	*pattachments;
		vec3_t		v[4];

		pattachments = (mstudioattachment_t *)((byte *)m_pStudioHeader + m_pStudioHeader->attachmentindex);
		Matrix3x4_VectorTransform( g_studio.bonestransform[pattachments[i].bone], pattachments[i].org, v[0] );
		Matrix3x4_VectorTransform( g_studio.bonestransform[pattachments[i].bone], pattachments[i].vectors[0], v[1] );
		Matrix3x4_VectorTransform( g_studio.bonestransform[pattachments[i].bone], pattachments[i].vectors[1], v[2] );
		Matrix3x4_VectorTransform( g_studio.bonestransform[pattachments[i].bone], pattachments[i].vectors[2], v[3] );

		pglBegin( GL_LINES );
		pglColor3f( 1, 0, 0 );
		pglVertex3fv( v[0] );
		pglColor3f( 1, 1, 1 );
		pglVertex3fv (v[1] );
		pglColor3f( 1, 0, 0 );
		pglVertex3fv (v[0] );
		pglColor3f( 1, 1, 1 );
		pglVertex3fv (v[2] );
		pglColor3f( 1, 0, 0 );
		pglVertex3fv (v[0] );
		pglColor3f( 1, 1, 1 );
		pglVertex3fv( v[3] );
		pglEnd();

		pglPointSize( 5.0f );
		pglColor3f( 0, 1, 0 );
		pglBegin( GL_POINTS );
		pglVertex3fv( v[0] );
		pglEnd();
		pglPointSize( 1.0f );
	}

	pglEnable( GL_TEXTURE_2D );
	pglEnable( GL_DEPTH_TEST );
}

/*
===============
R_StudioSetRemapColors

===============
*/
static void R_StudioSetRemapColors( int newTop, int newBottom )
{
	gEngfuncs.CL_AllocRemapInfo( RI.currententity, RI.currentmodel, newTop, newBottom );

	if( gEngfuncs.CL_GetRemapInfoForEntity( RI.currententity ))
	{
		gEngfuncs.CL_UpdateRemapInfo( RI.currententity, newTop, newBottom );
		m_fDoRemap = true;
	}
}

void R_StudioResetPlayerModels( void )
{
	memset( g_studio.player_models, 0, sizeof( g_studio.player_models ));
}

#if XASH_RAYTRACING
static model_t* RT_GetCurrentLocalPlayerModel()
{
    qboolean labcoat = RT_CVAR_TO_BOOL( _rt_labcoat );

	if( RT_CVAR_TO_UINT32( rt_labcoat_force ) == 1 )
    {
        labcoat = true;
    }
    else if( RT_CVAR_TO_UINT32( rt_labcoat_force ) == 2 )
    {
        labcoat = false;
    }
	
    if( labcoat )
    {
        char labcoat_model_path[ MAX_OSPATH ];
        Q_snprintf( labcoat_model_path,
                    sizeof( labcoat_model_path ),
                    "%s",
                    rt_cvars.rt_labcoat_model->string );

        gEngfuncs.fsapi->AllowDirectPaths( true );
        model_t* mdl = gEngfuncs.Mod_ForName( labcoat_model_path, false, false );
        gEngfuncs.fsapi->AllowDirectPaths( false );

		return mdl;
    }

    return NULL;
}
#endif

/*
===============
R_StudioSetupPlayerModel

===============
*/
static model_t *R_StudioSetupPlayerModel( int index )
{
	player_info_t	*info = gEngfuncs.pfnPlayerInfo( index );
	player_model_t	*state;

	state = &g_studio.player_models[index];

#if XASH_RAYTRACING
    if( ENGINE_GET_PARM( PARM_LOCAL_GAME ) )
    {
        model_t* ovrd_model = RT_GetCurrentLocalPlayerModel();

        if( ovrd_model != NULL )
        {
            state->model     = ovrd_model;
            state->name[ 0 ] = 0;

            return state->model;
        }
    }
#endif

	// g-cont: force for "dev-mode", non-local games and menu preview
	if(( gpGlobals->developer || !ENGINE_GET_PARM( PARM_LOCAL_GAME ) || !RI.drawWorld ) && info->model[0] )
	{
		if( Q_strcmp( state->name, info->model ))
		{
			Q_strncpy( state->name, info->model, sizeof( state->name ));
			state->name[sizeof( state->name ) - 1] = 0;

			Q_snprintf( state->modelname, sizeof( state->modelname ), "models/player/%s/%s.mdl", info->model, info->model );

			if( gEngfuncs.fsapi->FileExists( state->modelname, false ))
				state->model = gEngfuncs.Mod_ForName( state->modelname, false, true );
			else state->model = NULL;

			if( !state->model )
				state->model = RI.currententity->model;
		}
	}
	else
	{
		if( state->model != RI.currententity->model )
			state->model = RI.currententity->model;
		state->name[0] = 0;
	}

	return state->model;
}

/*
================
R_GetEntityRenderMode

check for texture flags
================
*/
int R_GetEntityRenderMode( cl_entity_t *ent )
{
	int		i, opaque, trans;
	mstudiotexture_t	*ptexture;
	cl_entity_t	*oldent;
	model_t		*model;
	studiohdr_t	*phdr;

	oldent = RI.currententity;
	RI.currententity = ent;

	if( ent->player ) // check it for real playermodel
		model = R_StudioSetupPlayerModel( ent->curstate.number - 1 );
	else model = ent->model;

	RI.currententity = oldent;

	if(( phdr = gEngfuncs.Mod_Extradata( mod_studio, model )) == NULL )
	{
		if( R_ModelOpaque( ent->curstate.rendermode ))
		{
			// forcing to choose right sorting type
			if(( model && model->type == mod_brush ) && FBitSet( model->flags, MODEL_TRANSPARENT ))
				return kRenderTransAlpha;
		}
		return ent->curstate.rendermode;
	}
	ptexture = (mstudiotexture_t *)((byte *)phdr + phdr->textureindex);

	for( opaque = trans = i = 0; i < phdr->numtextures; i++, ptexture++ )
	{
		// ignore chrome & additive it's just a specular-like effect
		if( FBitSet( ptexture->flags, STUDIO_NF_ADDITIVE ) && !FBitSet( ptexture->flags, STUDIO_NF_CHROME ))
			trans++;
		else opaque++;
	}

	// if model is more additive than opaque
	if( trans > opaque )
		return kRenderTransAdd;
	return ent->curstate.rendermode;
}

/*
===============
R_StudioClientEvents

===============
*/
static void R_StudioClientEvents( void )
{
	mstudioseqdesc_t	*pseqdesc;
	mstudioevent_t	*pevent;
	cl_entity_t	*e = RI.currententity;
	int		i, sequence;
	float		end, start;
	qboolean wrapped = false;
	qboolean teslaMuzzle = e == gEngfuncs.GetViewModel() && e->model &&
		!Q_stricmp( e->model->name, "models/weapons/view/v_tesla.mdl" );

	if( g_studio.frametime == 0.0 )
		return; // gamepaused

	// fill attachments with interpolated origin
	if( m_pStudioHeader->numattachments <= 0 )
	{
		Matrix3x4_OriginFromMatrix( g_studio.rotationmatrix, e->attachment[0] );
		Matrix3x4_OriginFromMatrix( g_studio.rotationmatrix, e->attachment[1] );
		Matrix3x4_OriginFromMatrix( g_studio.rotationmatrix, e->attachment[2] );
		Matrix3x4_OriginFromMatrix( g_studio.rotationmatrix, e->attachment[3] );
#if XASH_RAYTRACING
		{
			float scale = R_StudioViewmodelScale();
			if( scale != 1.0f )
			{
				for( i = 0; i < 4; i++ )
					R_StudioScaleViewmodelPoint( e->attachment[i], scale );
			}
		}
#endif
	}

#if !XASH_RAYTRACING
	if( FBitSet( e->curstate.effects, EF_MUZZLEFLASH ))
#else
    if( FBitSet( e->curstate.effects, EF_MUZZLEFLASH ) &&
        RT_CVAR_TO_FLOAT( rt_mzlflash ) > 0.0f )
#endif
	{
		// a rotating flash key keeps the flash out of volumetric scattering
		static int flashKey;
		dlight_t	*el;

		flashKey = ( flashKey + 1 ) % DLIGHT_KEY_FLASH_COUNT;
		el = gEngfuncs.CL_AllocElight( DLIGHT_KEY_FLASH_BASE + flashKey );

		ClearBits( e->curstate.effects, EF_MUZZLEFLASH );
#if !XASH_RAYTRACING
        VectorCopy( e->attachment[0], el->origin );
		el->die = gpGlobals->time + 0.05f;
		el->color.r = teslaMuzzle ? 64 : 255;
		el->color.g = teslaMuzzle ? 160 : 192;
		el->color.b = teslaMuzzle ? 255 : 64;
		el->decay = 320;
		el->radius = 24;
#else
        vec3_t original_pos, offsetted_pos;
        VectorCopy( e->attachment[ 0 ], original_pos );
        VectorCopy( original_pos, offsetted_pos );

        VectorCopy( original_pos, el->origin );
        el->die = gpGlobals->time + RT_CVAR_TO_FLOAT( rt_mzlflash_life );
		el->color.r = teslaMuzzle ? 64 : 255;
		el->color.g = teslaMuzzle ? 160 : 192;
		el->color.b = teslaMuzzle ? 255 : 64;
        el->decay  = 320 * RT_CVAR_TO_FLOAT( rt_mzlflash_decay );
        el->radius  = ( 24 + 24 * gEngfuncs.COM_RandomFloat( 0.0f, 1.0f ) *
                               RT_CVAR_TO_FLOAT( rt_mzlflash_size ) ) *
                      RT_CVAR_TO_FLOAT( rt_mzlflash );
        {
            vec3_t v_forward, v_right, v_up;
            AngleVectors( e->angles, v_forward, v_right, v_up );

            VectorMA( offsetted_pos,
                      METRIC_TO_QUAKEUNIT( RT_CVAR_TO_FLOAT( rt_mzlflash_f ) ),
                      v_forward,
                      offsetted_pos );

            VectorMA( offsetted_pos,
                      METRIC_TO_QUAKEUNIT( RT_CVAR_TO_FLOAT( rt_mzlflash_u ) ),
                      v_up,
                      offsetted_pos );

            const pmtrace_t trace =
                gEngfuncs.CL_TraceLine( original_pos, offsetted_pos, PM_NORMAL );

            // if started inside
            if( trace.startsolid )
            {
                if( RI.currententity == gEngfuncs.GetViewModel() )
                {
                    // fallback to camera position, if from first person view
                    VectorCopy( RI.vieworg, offsetted_pos );
                }
                else
                {
                    VectorCopy( original_pos, offsetted_pos );
                }
            }
            // if hit and plane is valid
            else if( trace.fraction < 1.0f && !trace.allsolid )
            {
                // endpos in on surface, offset a bit along its normal
                VectorMA( trace.endpos, 1.0f, trace.plane.normal, offsetted_pos );
            }

            VectorCopy( offsetted_pos, el->origin );
        }
#endif
	}
#if XASH_RAYTRACING
	else if( FBitSet( e->curstate.effects, EF_MUZZLEFLASH ) )
	{
		// Intensity zero disables the RT light without leaving the one-frame
		// effect bit latched on the entity.
		ClearBits( e->curstate.effects, EF_MUZZLEFLASH );
	}
#endif

	sequence = bound( 0, e->curstate.sequence, m_pStudioHeader->numseq - 1 );
	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + sequence;

	// no events for this animation
	if( pseqdesc->numevents == 0 )
		return;

	end = R_StudioEstimateFrame( e, pseqdesc );
	start = end - e->curstate.framerate * gpGlobals->frametime * pseqdesc->fps;
	pevent = (mstudioevent_t *)((byte *)m_pStudioHeader + pseqdesc->eventindex);

	if( e == gEngfuncs.GetViewModel() )
	{
		static model_t *eventModel = NULL;
		static int eventSequence = -1;
		static float eventAnimtime = -1.0f, eventFrame = 0.0f;
		static double eventTime = -1.0;
		// sequencetime can equal animtime throughout a viewmodel sequence. Using
		// that equality as "first frame" replays every past event on every draw.
		if( eventModel != e->model || eventSequence != sequence ||
			eventAnimtime != e->curstate.animtime || gpGlobals->time < eventTime )
			start = -0.01f;
		else
		{
			start = eventFrame;
			wrapped = FBitSet( pseqdesc->flags, STUDIO_LOOPING ) && end < start;
		}
		eventModel = e->model;
		eventSequence = sequence;
		eventAnimtime = e->curstate.animtime;
		eventFrame = end;
		eventTime = gpGlobals->time;
	}
	else if( e->latched.sequencetime == e->curstate.animtime )
	{
		if( !FBitSet( pseqdesc->flags, STUDIO_LOOPING ))
			start = -0.01f;
	}

	for( i = 0; i < pseqdesc->numevents; i++ )
	{
		// ignore all non-client-side events
		if( pevent[i].event < EVENT_CLIENT )
			continue;

		if( wrapped ? ((float)pevent[i].frame > start || pevent[i].frame <= end) :
			((float)pevent[i].frame > start && pevent[i].frame <= end) )
			gEngfuncs.pfnStudioEvent( &pevent[i], e );
	}
}

/*
===============
R_StudioGetForceFaceFlags

===============
*/
int R_StudioGetForceFaceFlags( void )
{
	return g_nForceFaceFlags;
}

/*
===============
R_StudioSetForceFaceFlags

===============
*/
void R_StudioSetForceFaceFlags( int flags )
{
	g_nForceFaceFlags = flags;
}

/*
===============
pfnStudioSetHeader

===============
*/
void R_StudioSetHeader( studiohdr_t *pheader )
{
	m_pStudioHeader = pheader;
	m_fDoRemap = false;
}

/*
===============
R_StudioSetRenderModel

===============
*/
void R_StudioSetRenderModel( model_t *model )
{
	RI.currentmodel = model;
}

/*
===============
R_StudioSetupRenderer

===============
*/
static void R_StudioSetupRenderer( int rendermode )
{
	studiohdr_t	*phdr = m_pStudioHeader;
	int		i;

	if( rendermode > kRenderTransAdd ) rendermode = 0;
	g_studio.rendermode = bound( 0, rendermode, kRenderTransAdd );

	pglTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
	pglDisable( GL_ALPHA_TEST );
	pglShadeModel( GL_SMOOTH );

	// a point to setup local to world transform for boneweighted models
	if( phdr && FBitSet( phdr->flags, STUDIO_HAS_BONEINFO ))
	{
		// NOTE: extended boneinfo goes immediately after bones
		mstudioboneinfo_t *boneinfo = (mstudioboneinfo_t *)((byte *)phdr + phdr->boneindex + phdr->numbones * sizeof( mstudiobone_t ));

		for( i = 0; i < phdr->numbones; i++ )
			Matrix3x4_ConcatTransforms( g_studio.worldtransform[i], g_studio.bonestransform[i], boneinfo[i].poseToBone );
	}
}

/*
===============
R_StudioRestoreRenderer

===============
*/
static void R_StudioRestoreRenderer( void )
{
	if( g_studio.rendermode != kRenderNormal )
		pglDisable( GL_BLEND );

	pglTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE );
	pglShadeModel( GL_FLAT );
	m_fDoRemap = false;
}

/*
===============
R_StudioSetChromeOrigin

===============
*/
void R_StudioSetChromeOrigin( void )
{
	VectorCopy( RI.vieworg, g_studio.chrome_origin );
}

/*
===============
pfnIsHardware

Xash3D is always works in hardware mode
===============
*/
static int pfnIsHardware( void )
{
	return 1;	// 0 is Software, 1 is OpenGL, 2 is Direct3D
}

/*
===============
R_StudioDrawPointsShadow

===============
*/
static void R_StudioDrawPointsShadow( void )
{
	float		*av, height;
	float		vec_x, vec_y;
	mstudiomesh_t	*pmesh;
	vec3_t		point;
	int		i, k;

	if( FBitSet( RI.currententity->curstate.effects, EF_NOSHADOW ))
		return;

	if( glState.stencilEnabled )
		pglEnable( GL_STENCIL_TEST );

	height = g_studio.lightspot[2] + 1.0f;
	vec_x = -g_studio.lightvec[0] * 8.0f;
	vec_y = -g_studio.lightvec[1] * 8.0f;

	for( k = 0; k < m_pSubModel->nummesh; k++ )
	{
		short	*ptricmds;

		pmesh = (mstudiomesh_t *)((byte *)m_pStudioHeader + m_pSubModel->meshindex) + k;
		ptricmds = (short *)((byte *)m_pStudioHeader + pmesh->triindex);

		r_stats.c_studio_polys += pmesh->numtris;

		while(( i = *( ptricmds++ )))
		{
			if( i < 0 )
			{
				pglBegin( GL_TRIANGLE_FAN );
				i = -i;
			}
			else
			{
				pglBegin( GL_TRIANGLE_STRIP );
			}


			for( ; i > 0; i--, ptricmds += 4 )
			{
				av = g_studio.verts[ptricmds[0]];
				point[0] = av[0] - (vec_x * ( av[2] - g_studio.lightspot[2] ));
				point[1] = av[1] - (vec_y * ( av[2] - g_studio.lightspot[2] ));
				point[2] = g_studio.lightspot[2] + 1.0f;

				pglVertex3fv( point );
			}

			pglEnd();
		}
	}

	if( glState.stencilEnabled )
		pglDisable( GL_STENCIL_TEST );
}

/*
===============
GL_StudioSetRenderMode

set rendermode for studiomodel
===============
*/
void GL_StudioSetRenderMode( int rendermode )
{
	switch( rendermode )
	{
	case kRenderNormal:
		break;
	case kRenderTransColor:
		pglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
		pglTexEnvi( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
		pglEnable( GL_BLEND );
		break;
	case kRenderTransAdd:
		pglTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
		pglColor4f( tr.blend, tr.blend, tr.blend, 1.0f );
		pglBlendFunc( GL_ONE, GL_ONE );
		pglDepthMask( GL_FALSE );
		pglEnable( GL_BLEND );
		break;
	default:
		pglTexEnvf( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
		pglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
		pglColor4f( 1.0f, 1.0f, 1.0f, tr.blend );
		pglDepthMask( GL_TRUE );
		pglEnable( GL_BLEND );
		break;
	}
}

/*
===============
GL_StudioDrawShadow

g-cont: don't modify this code it's 100% matched with
original GoldSrc code and used in some mods to enable
studio shadows with some asm tricks
===============
*/
static void GL_StudioDrawShadow( void )
{
	pglDepthMask( GL_TRUE );

	if( r_shadows.value && g_studio.rendermode != kRenderTransAdd && !FBitSet( RI.currentmodel->flags, STUDIO_AMBIENT_LIGHT ))
	{
		float	color = 1.0f - (tr.blend * 0.5f);

		pglDisable( GL_TEXTURE_2D );
		pglBlendFunc( GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA );
		pglEnable( GL_BLEND );
		pglColor4f( 0.0f, 0.0f, 0.0f, 1.0f - color );

		pglDepthFunc( GL_LESS );
		R_StudioDrawPointsShadow();
		pglDepthFunc( GL_LEQUAL );

		pglEnable( GL_TEXTURE_2D );
		pglDisable( GL_BLEND );
		pglColor4f( 1.0f, 1.0f, 1.0f, 1.0f );
		pglShadeModel( GL_SMOOTH );
	}
}

/*
====================
StudioRenderFinal

====================
*/
void R_StudioRenderFinal( void )
{
	int	i, rendermode;

	rendermode = R_StudioGetForceFaceFlags() ? kRenderTransAdd : RI.currententity->curstate.rendermode;
	R_StudioSetupRenderer( rendermode );

	if( r_drawentities->value == 2 )
	{
		R_StudioDrawBones();
	}
	else if( r_drawentities->value == 3 )
	{
		R_StudioDrawHulls();
	}
	else
	{
		for( i = 0; i < m_pStudioHeader->numbodyparts; i++ )
		{
			R_StudioSetupModel( i, (void**)&m_pBodyPart, (void**)&m_pSubModel );

			GL_StudioSetRenderMode( rendermode );
			R_StudioDrawPoints();
			GL_StudioDrawShadow();
		}
	}

	if( r_drawentities->value == 4 )
	{
		TriRenderMode( kRenderTransAdd );
		R_StudioDrawHulls( );
		TriRenderMode( kRenderNormal );
	}

	if( r_drawentities->value == 5 )
	{
		R_StudioDrawAbsBBox( );
	}

	if( r_drawentities->value == 6 )
	{
		R_StudioDrawAttachments();
	}

	if( r_drawentities->value == 7 )
	{
		vec3_t	origin;

		pglDisable( GL_TEXTURE_2D );
		pglDisable( GL_DEPTH_TEST );

		Matrix3x4_OriginFromMatrix( g_studio.rotationmatrix, origin );

		pglBegin( GL_LINES );
		pglColor3f( 1, 0.5, 0 );
		pglVertex3fv( origin );
		pglVertex3fv( g_studio.lightspot );
		pglEnd();

		pglBegin( GL_LINES );
		pglColor3f( 0, 0.5, 1 );
		VectorMA( g_studio.lightspot, -64.0f, g_studio.lightvec, origin );
		pglVertex3fv( g_studio.lightspot );
		pglVertex3fv( origin );
		pglEnd();

		pglPointSize( 5.0f );
		pglColor3f( 1, 0, 0 );
		pglBegin( GL_POINTS );
		pglVertex3fv( g_studio.lightspot );
		pglEnd();
		pglPointSize( 1.0f );

		pglEnable( GL_DEPTH_TEST );
		pglEnable( GL_TEXTURE_2D );
	}

	R_StudioRestoreRenderer();
}

/*
====================
StudioRenderModel

====================
*/
void R_StudioRenderModel( void )
{
	R_StudioSetChromeOrigin();
	R_StudioSetForceFaceFlags( 0 );

	if( RI.currententity->curstate.renderfx == kRenderFxGlowShell )
	{
		RI.currententity->curstate.renderfx = kRenderFxNone;

		R_StudioRenderFinal( );

		R_StudioSetForceFaceFlags( STUDIO_NF_CHROME );
		TriSpriteTexture( R_GetChromeSprite(), 0 );
		RI.currententity->curstate.renderfx = kRenderFxGlowShell;

		R_StudioRenderFinal( );
	}
	else
	{
		R_StudioRenderFinal( );
	}
}

/*
====================
StudioEstimateGait

====================
*/
void R_StudioEstimateGait( entity_state_t *pplayer )
{
	vec3_t	est_velocity;
	float	dt;

	dt = bound( 0.0f, g_studio.frametime, 1.0f );

	if( dt == 0.0f || m_pPlayerInfo->renderframe == tr.realframecount )
	{
		m_flGaitMovement = 0;
		return;
	}

	VectorSubtract( RI.currententity->origin, m_pPlayerInfo->prevgaitorigin, est_velocity );
	VectorCopy( RI.currententity->origin, m_pPlayerInfo->prevgaitorigin );
	m_flGaitMovement = VectorLength( est_velocity );

	if( dt <= 0.0f || m_flGaitMovement / dt < 5.0f )
	{
		m_flGaitMovement = 0.0f;
		est_velocity[0] = 0.0f;
		est_velocity[1] = 0.0f;
	}

	if( est_velocity[1] == 0.0f && est_velocity[0] == 0.0f )
	{
		float	flYawDiff = RI.currententity->angles[YAW] - m_pPlayerInfo->gaityaw;

		flYawDiff = flYawDiff - (int)(flYawDiff / 360) * 360;
		if( flYawDiff > 180.0f ) flYawDiff -= 360.0f;
		if( flYawDiff < -180.0f ) flYawDiff += 360.0f;

		if( dt < 0.25f )
			flYawDiff *= dt * 4.0f;
		else flYawDiff *= dt;

		m_pPlayerInfo->gaityaw += flYawDiff;
		m_pPlayerInfo->gaityaw = m_pPlayerInfo->gaityaw - (int)(m_pPlayerInfo->gaityaw / 360) * 360;

		m_flGaitMovement = 0.0f;
	}
	else
	{
		m_pPlayerInfo->gaityaw = ( atan2( est_velocity[1], est_velocity[0] ) * 180 / M_PI_F );
		if( m_pPlayerInfo->gaityaw > 180.0f ) m_pPlayerInfo->gaityaw = 180.0f;
		if( m_pPlayerInfo->gaityaw < -180.0f ) m_pPlayerInfo->gaityaw = -180.0f;
	}

}

/*
====================
StudioProcessGait

====================
*/
void R_StudioProcessGait( entity_state_t *pplayer )
{
	mstudioseqdesc_t	*pseqdesc;
	int		iBlend;
	float		dt, flYaw; // view direction relative to movement

	if( RI.currententity->curstate.sequence >= m_pStudioHeader->numseq )
		RI.currententity->curstate.sequence = 0;

	dt = bound( 0.0f, g_studio.frametime, 1.0f );

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + RI.currententity->curstate.sequence;

	R_StudioPlayerBlend( pseqdesc, &iBlend, &RI.currententity->angles[PITCH] );

	RI.currententity->latched.prevangles[PITCH] = RI.currententity->angles[PITCH];
	RI.currententity->curstate.blending[0] = iBlend;
	RI.currententity->latched.prevblending[0] = RI.currententity->curstate.blending[0];
	RI.currententity->latched.prevseqblending[0] = RI.currententity->curstate.blending[0];
	R_StudioEstimateGait( pplayer );

	// calc side to side turning
	flYaw = RI.currententity->angles[YAW] - m_pPlayerInfo->gaityaw;
	flYaw = flYaw - (int)(flYaw / 360) * 360;
	if( flYaw < -180.0f ) flYaw = flYaw + 360.0f;
	if( flYaw > 180.0f ) flYaw = flYaw - 360.0f;

	if( flYaw > 120.0f )
	{
		m_pPlayerInfo->gaityaw = m_pPlayerInfo->gaityaw - 180.0f;
		m_flGaitMovement = -m_flGaitMovement;
		flYaw = flYaw - 180.0f;
	}
	else if( flYaw < -120.0f )
	{
		m_pPlayerInfo->gaityaw = m_pPlayerInfo->gaityaw + 180.0f;
		m_flGaitMovement = -m_flGaitMovement;
		flYaw = flYaw + 180.0f;
	}

	// adjust torso
	RI.currententity->curstate.controller[0] = ((flYaw / 4.0f) + 30.0f) / (60.0f / 255.0f);
	RI.currententity->curstate.controller[1] = ((flYaw / 4.0f) + 30.0f) / (60.0f / 255.0f);
	RI.currententity->curstate.controller[2] = ((flYaw / 4.0f) + 30.0f) / (60.0f / 255.0f);
	RI.currententity->curstate.controller[3] = ((flYaw / 4.0f) + 30.0f) / (60.0f / 255.0f);
	RI.currententity->latched.prevcontroller[0] = RI.currententity->curstate.controller[0];
	RI.currententity->latched.prevcontroller[1] = RI.currententity->curstate.controller[1];
	RI.currententity->latched.prevcontroller[2] = RI.currententity->curstate.controller[2];
	RI.currententity->latched.prevcontroller[3] = RI.currententity->curstate.controller[3];

	RI.currententity->angles[YAW] = m_pPlayerInfo->gaityaw;
	if( RI.currententity->angles[YAW] < -0 ) RI.currententity->angles[YAW] += 360.0f;
	RI.currententity->latched.prevangles[YAW] = RI.currententity->angles[YAW];

	if( pplayer->gaitsequence >= m_pStudioHeader->numseq )
		pplayer->gaitsequence = 0;

	pseqdesc = (mstudioseqdesc_t *)((byte *)m_pStudioHeader + m_pStudioHeader->seqindex) + pplayer->gaitsequence;

	// calc gait frame
	if( pseqdesc->linearmovement[0] > 0 )
		m_pPlayerInfo->gaitframe += (m_flGaitMovement / pseqdesc->linearmovement[0]) * pseqdesc->numframes;
	else m_pPlayerInfo->gaitframe += pseqdesc->fps * dt;

	// do modulo
	m_pPlayerInfo->gaitframe = m_pPlayerInfo->gaitframe - (int)(m_pPlayerInfo->gaitframe / pseqdesc->numframes) * pseqdesc->numframes;
	if( m_pPlayerInfo->gaitframe < 0 ) m_pPlayerInfo->gaitframe += pseqdesc->numframes;
}

/*
===============
R_StudioDrawPlayer

===============
*/
static int R_StudioDrawPlayer( int flags, entity_state_t *pplayer )
{
	int	m_nPlayerIndex;
	alight_t	lighting;
	vec3_t	dir;

	m_nPlayerIndex = pplayer->number - 1;

	if( m_nPlayerIndex < 0 || m_nPlayerIndex >= ENGINE_GET_PARM( PARM_MAX_CLIENTS ) )
		return 0;

	RI.currentmodel = R_StudioSetupPlayerModel( m_nPlayerIndex );
	if( RI.currentmodel == NULL )
		return 0;

	R_StudioSetHeader((studiohdr_t *)gEngfuncs.Mod_Extradata( mod_studio, RI.currentmodel ));

	if( pplayer->gaitsequence )
	{
		vec3_t orig_angles;

		m_pPlayerInfo = pfnPlayerInfo( m_nPlayerIndex );
		VectorCopy( RI.currententity->angles, orig_angles );

		R_StudioProcessGait( pplayer );

		m_pPlayerInfo->gaitsequence = pplayer->gaitsequence;
		m_pPlayerInfo = NULL;

		R_StudioSetUpTransform( RI.currententity );
		VectorCopy( orig_angles, RI.currententity->angles );
	}
	else
	{
		RI.currententity->curstate.controller[0] = 127;
		RI.currententity->curstate.controller[1] = 127;
		RI.currententity->curstate.controller[2] = 127;
		RI.currententity->curstate.controller[3] = 127;
		RI.currententity->latched.prevcontroller[0] = RI.currententity->curstate.controller[0];
		RI.currententity->latched.prevcontroller[1] = RI.currententity->curstate.controller[1];
		RI.currententity->latched.prevcontroller[2] = RI.currententity->curstate.controller[2];
		RI.currententity->latched.prevcontroller[3] = RI.currententity->curstate.controller[3];

		m_pPlayerInfo = pfnPlayerInfo( m_nPlayerIndex );
		m_pPlayerInfo->gaitsequence = 0;

		R_StudioSetUpTransform( RI.currententity );
	}

	if( flags & STUDIO_RENDER )
	{
		// see if the bounding box lets us trivially reject, also sets
		if( !R_StudioCheckBBox( ))
			return 0;

		r_stats.c_studio_models_drawn++;
		g_studio.framecount++; // render data cache cookie

		if( m_pStudioHeader->numbodyparts == 0 )
			return 1;
	}

	m_pPlayerInfo = pfnPlayerInfo( m_nPlayerIndex );
	R_StudioSetupBones( RI.currententity );
	R_StudioSaveBones( );

	m_pPlayerInfo->renderframe = tr.realframecount;
	m_pPlayerInfo = NULL;

	if( flags & STUDIO_EVENTS )
	{
		R_StudioCalcAttachments( );
		R_StudioClientEvents( );

		// copy attachments into global entity array
		if( RI.currententity->index > 0 )
		{
			cl_entity_t *ent = gEngfuncs.GetEntityByIndex( RI.currententity->index );
			memcpy( ent->attachment, RI.currententity->attachment, sizeof( vec3_t ) * 4 );
		}
	}

	if( flags & STUDIO_RENDER )
	{
		if( cl_himodels->value && RI.currentmodel != RI.currententity->model  )
		{
			// show highest resolution multiplayer model
			RI.currententity->curstate.body = 255;
		}

		if( !( !gpGlobals->developer && ENGINE_GET_PARM( PARM_MAX_CLIENTS ) == 1 ) && ( RI.currentmodel == RI.currententity->model ))
			RI.currententity->curstate.body = 1; // force helmet

		lighting.plightvec = dir;
		R_StudioDynamicLight( RI.currententity, &lighting );

		R_StudioEntityLight( &lighting );

		// model and frame independant
		R_StudioSetupLighting( &lighting );

		m_pPlayerInfo = pfnPlayerInfo( m_nPlayerIndex );

		// get remap colors
		g_nTopColor = m_pPlayerInfo->topcolor;
		g_nBottomColor = m_pPlayerInfo->bottomcolor;

		if( g_nTopColor < 0 ) g_nTopColor = 0;
		if( g_nTopColor > 360 ) g_nTopColor = 360;
		if( g_nBottomColor < 0 ) g_nBottomColor = 0;
		if( g_nBottomColor > 360 ) g_nBottomColor = 360;

		R_StudioSetRemapColors( g_nTopColor, g_nBottomColor );

		R_StudioRenderModel( );
		m_pPlayerInfo = NULL;
		
		if( pplayer->weaponmodel )
        {
#if XASH_RAYTRACING
            rt_state.curStudioWeaponModel = pplayer->weaponmodel;
#endif

			cl_entity_t	saveent = *RI.currententity;
			model_t		*pweaponmodel = gEngfuncs.pfnGetModelByIndex( pplayer->weaponmodel );
			studiohdr_t	*pweaponheader = (studiohdr_t *)gEngfuncs.Mod_Extradata( mod_studio, pweaponmodel );

			// Save restoration can expose the player's weapon index for a frame
			// before that model is registered. Mod_Extradata returns NULL in that
			// transition; skip the attachment instead of dereferencing a missing
			// studio header in R_StudioMergeBones.
			if( pweaponmodel && pweaponheader )
			{
				m_pStudioHeader = pweaponheader;
				R_StudioMergeBones( RI.currententity, pweaponmodel );
				R_StudioSetupLighting( &lighting );
				R_StudioRenderModel( );
				R_StudioCalcAttachments( );
			}

			*RI.currententity = saveent;

#if XASH_RAYTRACING
            rt_state.curStudioWeaponModel = 0;
#endif
		}
	}

	return 1;
}

/*
===============
R_StudioDrawViewmodelArms

Weapons converted to the uniform arms rig (tools/viewmodels in the
orchestration repo) carry arms_* bones and no hands of their own. The arms
model is drawn with those bones copied from the weapon, the same way
R_StudioDrawPlayer attaches p_ weapon models. A second model on the entity
gets its own RT primitive IDs (see hashStudioPrimitive).
===============
*/
static void R_StudioDrawViewmodelArms( alight_t *lighting )
{
	static model_t	*arms;
	static char	armsPath[MAX_QPATH];
	cl_entity_t	saveent;
	model_t		*savemodel;
	studiohdr_t	*saveheader, *armsheader;
	int		i;

	if( !r_viewmodel_arms || !r_viewmodel_arms->string[0] )
		return;

	for( i = 0; i < g_studio.cached_numbones; i++ )
	{
		if( !Q_stricmp( g_studio.cached_bonenames[i], "arms_R_hand" ))
			break;
	}
	if( i >= g_studio.cached_numbones )
		return; // not a rigged weapon

	if( !arms || Q_strcmp( armsPath, r_viewmodel_arms->string ))
	{
		Q_strncpy( armsPath, r_viewmodel_arms->string, sizeof( armsPath ));
		arms = gEngfuncs.Mod_ForName( armsPath, false, false );
		if( arms && arms->type != mod_studio )
			arms = NULL;
		if( !arms )
			gEngfuncs.Con_Printf( S_WARN "r_viewmodel_arms: can't load %s\n", armsPath );
	}
	if( !arms )
		return;

	armsheader = (studiohdr_t *)gEngfuncs.Mod_Extradata( mod_studio, arms );
	if( !armsheader )
		return;

	saveent = *RI.currententity;
	savemodel = RI.currentmodel;
	saveheader = m_pStudioHeader;

	RI.currentmodel = arms;
	m_pStudioHeader = armsheader;
	RI.currententity->curstate.body = 0;
	RI.currententity->curstate.skin = 0;

	R_StudioMergeBones( RI.currententity, arms );
	R_StudioSetupLighting( lighting );
	R_StudioRenderModel( );

	*RI.currententity = saveent;
	RI.currentmodel = savemodel;
	m_pStudioHeader = saveheader;
}

/*
===============
R_StudioDrawModel

===============
*/
static int R_StudioDrawModel( int flags )
{
	alight_t	lighting;
	vec3_t	dir;

	if( RI.currententity->curstate.renderfx == kRenderFxDeadPlayer )
	{
		entity_state_t	deadplayer;
		int		result;

		if( RI.currententity->curstate.renderamt <= 0 ||
			RI.currententity->curstate.renderamt > ENGINE_GET_PARM( PARM_MAX_CLIENTS ) )
			return 0;

		// get copy of player
		deadplayer = *R_StudioGetPlayerState( RI.currententity->curstate.renderamt - 1 );

		// clear weapon, movement state
		deadplayer.number = RI.currententity->curstate.renderamt;
		deadplayer.weaponmodel = 0;
		deadplayer.gaitsequence = 0;

		deadplayer.movetype = MOVETYPE_NONE;
		VectorCopy( RI.currententity->curstate.angles, deadplayer.angles );
		VectorCopy( RI.currententity->curstate.origin, deadplayer.origin );

		g_studio.interpolate = false;
		result = R_StudioDrawPlayer( flags, &deadplayer ); // draw as though it were a player
		g_studio.interpolate = true;

		return result;
	}

	R_StudioSetHeader((studiohdr_t *)gEngfuncs.Mod_Extradata( mod_studio, RI.currentmodel ));

	R_StudioSetUpTransform( RI.currententity );

	if( flags & STUDIO_RENDER )
	{
		// see if the bounding box lets us trivially reject, also sets
		if( !R_StudioCheckBBox( ))
			return 0;

		r_stats.c_studio_models_drawn++;
		g_studio.framecount++; // render data cache cookie

		if( m_pStudioHeader->numbodyparts == 0 )
			return 1;
	}

	if( RI.currententity->curstate.movetype == MOVETYPE_FOLLOW )
		R_StudioMergeBones( RI.currententity, RI.currentmodel );
	else if( !R_RagdollApplyPose( RI.currententity, m_pStudioHeader, g_studio.bonestransform ))
        R_StudioSetupBones( RI.currententity );

	R_StudioSaveBones();

	if( flags & STUDIO_EVENTS )
	{
		R_StudioCalcAttachments( );
		R_StudioClientEvents( );

		// copy attachments into global entity array
		if( RI.currententity->index > 0 )
		{
			cl_entity_t *ent = gEngfuncs.GetEntityByIndex( RI.currententity->index );
			memcpy( ent->attachment, RI.currententity->attachment, sizeof( vec3_t ) * 4 );
		}
	}

	if( flags & STUDIO_RENDER )
	{
		lighting.plightvec = dir;
		R_StudioDynamicLight( RI.currententity, &lighting );

		R_StudioEntityLight( &lighting );

		// model and frame independant
		R_StudioSetupLighting( &lighting );

		// get remap colors
		g_nTopColor = RI.currententity->curstate.colormap & 0xFF;
		g_nBottomColor = (RI.currententity->curstate.colormap & 0xFF00) >> 8;

		R_StudioSetRemapColors( g_nTopColor, g_nBottomColor );

#if XASH_RAYTRACING
		if( RI.currententity->index > 0 && RI.currententity != gEngfuncs.GetViewModel( ))
			RT_AddModelLights( RI.currententity, m_pStudioHeader, (const matrix3x4 *)g_studio.bonestransform );
#endif
		R_StudioRenderModel();

		if( RI.currententity == gEngfuncs.GetViewModel( ))
		{
			R_StudioDrawViewmodelArms( &lighting );
#if XASH_RAYTRACING
			{
				const float scale = R_StudioViewmodelScale();
				if( r_viewmodel_scale && r_viewmodel_scale->value != scale )
					gEngfuncs.Cvar_SetValue( "r_viewmodel_scale", scale );
			}
#endif
		}
	}

	return 1;
}

/*
=================
R_StudioDrawModelInternal
=================
*/
void R_StudioDrawModelInternal( cl_entity_t *e, int flags )
{
#if !XASH_RAYTRACING
	if( !RI.drawWorld )
#else
    if( 1 )
#endif
	{
		PROF_BEGIN( studioStart );
		if( e->player )
			R_StudioDrawPlayer( flags, &e->curstate );
		else R_StudioDrawModel( flags );
		PROF_END( PROF_STUDIO, studioStart );
		R_ProfCount( PROFC_STUDIOMODELS, 1 );
	}
	else
	{
		// select the properly method
		if( e->player )
			pStudioDraw->StudioDrawPlayer( flags, R_StudioGetPlayerState( e->index - 1 ));
		else pStudioDraw->StudioDrawModel( flags );
	}
}

/*
=================
R_DrawStudioModel
=================
*/
void R_DrawStudioModel( cl_entity_t *e )
{
#if XASH_RAYTRACING
	vec3_t	mins, maxs;
#endif
	if( FBitSet( RI.params, RP_ENVVIEW ))
		return;
#if XASH_RAYTRACING
	if( RT_IsStudioEntityCulled( e ) || R_EntityTooFar( e ))
		return;
	// ragdolls are sent wherever they lie. At rest in a place that has nothing to do with this one they are not drawn
	if( WORLDMODEL && FBitSet( WORLDMODEL->flags, MODEL_MESH ) && R_RagdollBounds( e, mins, maxs ) && RD_Frozen( e->index ))
	{
		VectorAverage( mins, maxs, mins );
		if( !gEngfuncs.Mod_LightMatters( RI.vieworg, mins )) return;
	}
#endif

	R_StudioSetupTimings();

	if( e->player )
	{
#if !XASH_RAYTRACING
		R_StudioDrawModelInternal( e, STUDIO_RENDER|STUDIO_EVENTS );
#else
		if( RP_LOCALCLIENT( e ) && !ENGINE_GET_PARM( PARM_THIRDPERSON ) )
        {
            // if trying to draw a local player viewer model (not viewmodel) from first-person:
            // skip third person model events, so muzzle flashes aren't drawn,
            // gluon and tau beams have correct source position
            R_StudioDrawModelInternal( e, STUDIO_RENDER );
        }
        else
        {
            R_StudioDrawModelInternal( e, STUDIO_RENDER | STUDIO_EVENTS );
        }
#endif
	}
	else
	{
		if( e->curstate.movetype == MOVETYPE_FOLLOW && e->curstate.aiment > 0 )
		{
			cl_entity_t *parent = gEngfuncs.GetEntityByIndex( e->curstate.aiment );

			if( parent && parent->model && parent->model->type == mod_studio )
			{
				RI.currententity = parent;
				R_StudioDrawModelInternal( RI.currententity, 0 );
				VectorCopy( parent->curstate.origin, e->curstate.origin );
				VectorCopy( parent->origin, e->origin );
				RI.currententity = e;
				RI.currentmodel = e->model;
			}
		}

		R_StudioDrawModelInternal( e, STUDIO_RENDER|STUDIO_EVENTS );
	}
}

/*
=================
R_RunViewmodelEvents
=================
*/
void R_RunViewmodelEvents( void )
{
	int	i;
	vec3_t simorg;

	if( r_drawviewmodel->value == 0 )
		return;

	if( ENGINE_GET_PARM( PARM_THIRDPERSON ))
		return;

	// ignore in thirdperson, camera view or client is died
	if( !RP_NORMALPASS() || ENGINE_GET_PARM( PARM_LOCAL_HEALTH ) <= 0 || !CL_IsViewEntityLocalPlayer())
		return;

	RI.currententity = gEngfuncs.GetViewModel();

	if( !RI.currententity->model || RI.currententity->model->type != mod_studio )
		return;

	R_StudioSetupTimings();

	gEngfuncs.GetPredictedOrigin( simorg );
	for( i = 0; i < 4; i++ )
		VectorCopy( simorg, RI.currententity->attachment[i] );
	RI.currentmodel = RI.currententity->model;

	R_StudioDrawModelInternal( RI.currententity, STUDIO_EVENTS );
}

/*
=================
R_GatherPlayerLight
=================
*/
void R_GatherPlayerLight( void )
{
	cl_entity_t	*view = gEngfuncs.GetViewModel();
	colorVec		c;

	tr.ignore_lightgamma = true;
	c = R_LightPoint( view->origin );
	tr.ignore_lightgamma = false;
	gEngfuncs.SetLocalLightLevel( ( c.r + c.g + c.b ) / 3 );
}

/*
=================
R_DrawViewModel
=================
*/
void R_DrawViewModel( void )
{
	cl_entity_t	*view = gEngfuncs.GetViewModel();

	R_GatherPlayerLight();

	if( r_drawviewmodel->value == 0 )
		return;

	if( ENGINE_GET_PARM( PARM_THIRDPERSON ))
		return;

	// ignore in thirdperson, camera view or client is died
	if( !RP_NORMALPASS() || ENGINE_GET_PARM( PARM_LOCAL_HEALTH ) <= 0 || !CL_IsViewEntityLocalPlayer())
		return;

	tr.blend = CL_FxBlend( view ) / 255.0f;
	if( !R_ModelOpaque( view->curstate.rendermode ) && tr.blend <= 0.0f )
		return; // invisible ?

	RI.currententity = view;

	if( !RI.currententity->model )
		return;

	// adjust the depth range to prevent view model from poking into walls
	pglDepthRange( gldepthmin, gldepthmin + 0.3f * ( gldepthmax - gldepthmin ));
	RI.currentmodel = RI.currententity->model;

	// backface culling for left-handed weapons
	if( R_AllowFlipViewModel( RI.currententity ) || g_iBackFaceCull )
	{
		tr.fFlipViewModel = true;
		pglFrontFace( GL_CW );
	}

	switch( RI.currententity->model->type )
	{
	case mod_alias:
		R_DrawAliasModel( RI.currententity );
		break;
	case mod_studio:
		R_StudioSetupTimings();
		R_StudioDrawModelInternal( RI.currententity, STUDIO_RENDER );
		break;
	}

	// restore depth range
	pglDepthRange( gldepthmin, gldepthmax );

	// backface culling for left-handed weapons
	if( R_AllowFlipViewModel( RI.currententity ) || g_iBackFaceCull )
	{
		tr.fFlipViewModel = false;
		pglFrontFace( GL_CCW );
	}
}

/*
====================
R_StudioLoadTexture

load model texture with unique name
====================
*/
static void R_StudioLoadTexture( model_t *mod, studiohdr_t *phdr, mstudiotexture_t *ptexture )
{
	size_t		size;
	int		flags = 0;
	char		texname[128], name[128], mdlname[128];
	texture_t		*tx = NULL;

	const skel_header_t	*skel = Skel_FromStudio( phdr );

	if( skel )
	{
		// modern models embed complete image files
		const skel_texture_t *image = SKEL_DATA( phdr, skel_texture_t, skel->textureindex )
			+ ( ptexture - (mstudiotexture_t *)((byte *)phdr + phdr->textureindex));

		Q_strncpy( mdlname, mod->name, sizeof( mdlname ));
		COM_StripExtension( mdlname );
		Q_snprintf( texname, sizeof( texname ), "#%s/%s.%s", mdlname, ptexture->name, image->extension );
		if( FBitSet( ENGINE_GET_PARM( PARM_FEATURES ), ENGINE_IMPROVED_LINETRACE ) && FBitSet( ptexture->flags, STUDIO_NF_MASKED ))
			flags |= TF_KEEP_SOURCE;
		if( image->datasize )
			ptexture->index = GL_LoadTexture( texname, (byte *)phdr + image->dataindex, image->datasize, flags );
		else
		{
			byte	pixels[4 * 4 * 4];
			int	i;

			for( i = 0; i < (int)sizeof( pixels ); i++ )
				pixels[i] = ( i % 4 == 3 && !FBitSet( ptexture->flags, STUDIO_NF_MASKED )) ? 255 : image->color[i % 4];
			ptexture->index = GL_CreateTexture( texname, 4, 4, pixels, flags );
		}
		if( !ptexture->index ) ptexture->index = tr.defaultTexture;
		return;
	}

	if( ptexture->flags & STUDIO_NF_NORMALMAP )
		flags |= (TF_NORMALMAP);

	// store some textures for remapping
	if( !Q_strnicmp( ptexture->name, "DM_Base", 7 ) || !Q_strnicmp( ptexture->name, "remap", 5 ))
	{
		int	i, size;
		char	val[6];
		byte	*pixels;

		i = mod->numtextures;
		mod->textures = (texture_t **)Mem_Realloc( mod->mempool, mod->textures, ( i + 1 ) * sizeof( texture_t* ));
		size = ptexture->width * ptexture->height + 768;
		tx = Mem_Calloc( mod->mempool, sizeof( *tx ) + size );
		mod->textures[i] = tx;

		// store ranges into anim_min, anim_max etc
		if( !Q_strnicmp( ptexture->name, "DM_Base", 7 ))
		{
			Q_strncpy( tx->name, "DM_Base", sizeof( tx->name ));
			tx->anim_min = PLATE_HUE_START; // topcolor start
			tx->anim_max = PLATE_HUE_END; // topcolor end
			// bottomcolor start always equal is (topcolor end + 1)
			tx->anim_total = SUIT_HUE_END;// bottomcolor end
		}
		else
		{
			Q_strncpy( tx->name, "DM_User", sizeof( tx->name )); // custom remapped
			Q_strncpy( val, ptexture->name + 7, 4 );
			tx->anim_min = bound( 0, Q_atoi( val ), 255 ); // topcolor start
			Q_strncpy( val, ptexture->name + 11, 4 );
			tx->anim_max = bound( 0, Q_atoi( val ), 255 ); // topcolor end
			// bottomcolor start always equal is (topcolor end + 1)
			Q_strncpy( val, ptexture->name + 15, 4 );
			tx->anim_total = bound( 0, Q_atoi( val ), 255 ); // bottomcolor end
		}

		tx->width = ptexture->width;
		tx->height = ptexture->height;

		// the pixels immediately follow the structures
		pixels = (byte *)phdr + ptexture->index;
		memcpy( tx+1, pixels, size );

		ptexture->flags |= STUDIO_NF_COLORMAP;	// yes, this is colormap image
		flags |= TF_FORCE_COLOR;

		mod->numtextures++;	// done
	}

	Q_strncpy( mdlname, mod->name, sizeof( mdlname ));
	COM_FileBase( ptexture->name, name );
	COM_StripExtension( mdlname );

	if( FBitSet( ptexture->flags, STUDIO_NF_NOMIPS ))
		SetBits( flags, TF_NOMIPMAP );

	// NOTE: replace index with pointer to start of imagebuffer, ImageLib expected it
	//ptexture->index = (int)((byte *)phdr) + ptexture->index;
	gEngfuncs.Image_SetMDLPointer((byte *)phdr + ptexture->index);
	size = sizeof( mstudiotexture_t ) + ptexture->width * ptexture->height + 768;

	if( FBitSet( ENGINE_GET_PARM( PARM_FEATURES ), ENGINE_IMPROVED_LINETRACE ) && FBitSet( ptexture->flags, STUDIO_NF_MASKED ))
		flags |= TF_KEEP_SOURCE; // Paranoia2 texture alpha-tracing

	// build the texname
	Q_snprintf( texname, sizeof( texname ), "#%s/%s.mdl", mdlname, name );
	ptexture->index = GL_LoadTexture( texname, (byte *)ptexture, size, flags );

	if( !ptexture->index )
	{
		ptexture->index = tr.defaultTexture;
	}
	else if( tx )
	{
		// duplicate texnum for easy acess
		tx->gl_texturenum = ptexture->index;
	}
}

/*
=================
Mod_StudioLoadTextures
=================
*/
void Mod_StudioLoadTextures( model_t *mod, void *data )
{
	studiohdr_t	*phdr = (studiohdr_t *)data;
	mstudiotexture_t	*ptexture;
	int		i;

	if( !phdr )
		return;

	ptexture = (mstudiotexture_t *)(((byte *)phdr) + phdr->textureindex);
	if( phdr->textureindex > 0 && phdr->numtextures <= MAXSTUDIOSKINS )
	{
		for( i = 0; i < phdr->numtextures; i++ )
			R_StudioLoadTexture( mod, phdr, &ptexture[i] );
	}
}

/*
=================
Mod_StudioUnloadTextures
=================
*/
void Mod_StudioUnloadTextures( void *data )
{
	studiohdr_t	*phdr = (studiohdr_t *)data;
	mstudiotexture_t	*ptexture;
	int		i;

	R_StillForget();	// its triangles go, too

	if( !phdr )
		return;

	ptexture = (mstudiotexture_t *)(((byte *)phdr) + phdr->textureindex);

	// release all textures
	for( i = 0; i < phdr->numtextures; i++ )
	{
		if( ptexture[i].index == tr.defaultTexture )
			continue;
		GL_FreeTexture( ptexture[i].index );
	}
}

static model_t *pfnModelHandle( int modelindex )
{
	return gEngfuncs.pfnGetModelByIndex( modelindex );
}

static void *pfnMod_CacheCheck( struct cache_user_s *c )
{
	return gEngfuncs.Mod_CacheCheck( c );
}

static void *pfnMod_StudioExtradata( model_t *mod )
{
	return gEngfuncs.Mod_Extradata( mod_studio, mod );
}

static void pfnMod_LoadCacheFile( const char *path, struct cache_user_s *cu )
{
	gEngfuncs.Mod_LoadCacheFile( path, cu );
}

static cvar_t *pfnGetCvarPointer( const char *name )
{
	return (cvar_t*)gEngfuncs.pfnGetCvarPointer( name, 0 );
}

static void *pfnMod_Calloc( int number, size_t size )
{
	return gEngfuncs.Mod_Calloc( number, size );
}

static engine_studio_api_t gStudioAPI =
{
	pfnMod_Calloc,
	pfnMod_CacheCheck,
	pfnMod_LoadCacheFile,
	pfnMod_ForName,
	pfnMod_StudioExtradata,
	pfnModelHandle,
	pfnGetCurrentEntity,
	pfnPlayerInfo,
	R_StudioGetPlayerState,
	pfnGetViewEntity,
	pfnGetEngineTimes,
	pfnGetCvarPointer,
	pfnGetViewInfo,
	R_GetChromeSprite,
	pfnGetModelCounters,
	pfnGetAliasScale,
	pfnStudioGetBoneTransform,
	pfnStudioGetLightTransform,
	pfnStudioGetAliasTransform,
	pfnStudioGetRotationMatrix,
	R_StudioSetupModel,
	R_StudioCheckBBox,
	R_StudioDynamicLight,
	R_StudioEntityLight,
	R_StudioSetupLighting,
	R_StudioDrawPoints,
	R_StudioDrawHulls,
	R_StudioDrawAbsBBox,
	R_StudioDrawBones,
	(void*)R_StudioSetupSkin,
	R_StudioSetRemapColors,
	R_StudioSetupPlayerModel,
	R_StudioClientEvents,
	R_StudioGetForceFaceFlags,
	R_StudioSetForceFaceFlags,
	(void*)R_StudioSetHeader,
	R_StudioSetRenderModel,
	R_StudioSetupRenderer,
	R_StudioRestoreRenderer,
	R_StudioSetChromeOrigin,
	pfnIsHardware,
	GL_StudioDrawShadow,
	GL_StudioSetRenderMode,
	R_StudioSetRenderamt,
	R_StudioSetCullState,
	R_StudioRenderShadow,
};

static r_studio_interface_t gStudioDraw =
{
	STUDIO_INTERFACE_VERSION,
	R_StudioDrawModel,
	R_StudioDrawPlayer,
};

/*
===============
CL_InitStudioAPI

Initialize client studio
===============
*/
void CL_InitStudioAPI( void )
{
	pStudioDraw = &gStudioDraw;
#if XASH_RAYTRACING
	rt_viewmodel_reach = gEngfuncs.Cvar_Get( "rt_viewmodel_reach", "0.5", FCVAR_ARCHIVE,
		"roster viewmodel animated forward reach in metres (0 disables, 0.05-2; never enlarges)" );
	r_viewmodel_scale = gEngfuncs.Cvar_Get( "r_viewmodel_scale", "1", 0,
		"read-only: current viewmodel scale about the eye (effects divide it out)" );
#endif

	r_viewmodel_arms = gEngfuncs.Cvar_Get( "r_viewmodel_arms", "models/weapons/view/v_arms.mdl", 0,
		"arms model drawn on view models that carry the arms_* rig (empty disables)" );

	// trying to grab them from client.dll
	cl_righthand = gEngfuncs.pfnGetCvarPointer( "cl_righthand", 0 );

	if( cl_righthand == NULL )
		cl_righthand = gEngfuncs.Cvar_Get( "cl_righthand", "0", FCVAR_ARCHIVE, "flip viewmodel (left to right)" );

	// Xash will be used internal StudioModelRenderer
	if( gEngfuncs.pfnGetStudioModelInterface( STUDIO_INTERFACE_VERSION, &pStudioDraw, &gStudioAPI ))
		return;

	// NOTE: we always return true even if game interface was not correct
	// because we need Draw our StudioModels
	// just restore pointer to builtin function
	pStudioDraw = &gStudioDraw;
}
