/*
gl_rmain.c - renderer main loop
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

#include "gl_local.h"
#include "gl_wounds.h"
#include "gl_budget.h"
#include "gl_fire.h"
#include "gl_ragdoll.h"
#include "gl_weather.h"
#include "xash3d_mathlib.h"
#include "library.h"
#include "beamdef.h"
#include "particledef.h"
#include "entity_types.h"
#include <stdio.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#define IsLiquidContents( cnt )	( cnt == CONTENTS_WATER || cnt == CONTENTS_SLIME || cnt == CONTENTS_LAVA )

float		gldepthmin, gldepthmax;
ref_instance_t	RI;
static ref_instance_t r_scene_instances[MAX_DRAW_STACK];

static int R_RankForRenderMode( int rendermode )
{
	switch( rendermode )
	{
	case kRenderTransTexture:
		return 1;	// draw second
	case kRenderTransAdd:
		return 2;	// draw third
	case kRenderGlow:
		return 3;	// must be last!
	}
	return 0;
}

void R_AllowFog( qboolean allowed )
{
	if( allowed )
	{
		if( glState.isFogEnabled )
			pglEnable( GL_FOG );
	}
	else
	{
		if( glState.isFogEnabled )
			pglDisable( GL_FOG );
	}
}

/*
===============
R_OpaqueEntity

Opaque entity can be brush or studio model but sprite
===============
*/
static qboolean R_OpaqueEntity( cl_entity_t *ent )
{
	if( R_GetEntityRenderMode( ent ) == kRenderNormal )
		return true;
	return false;
}

/*
===============
R_TransEntityCompare

Sorting translucent entities by rendermode then by distance
===============
*/
static int R_TransEntityCompare( const void *a, const void *b )
{
	cl_entity_t	*ent1, *ent2;
	vec3_t		vecLen, org;
	float		dist1, dist2;
	int		rendermode1;
	int		rendermode2;

	ent1 = *(cl_entity_t **)a;
	ent2 = *(cl_entity_t **)b;
	rendermode1 = R_GetEntityRenderMode( ent1 );
	rendermode2 = R_GetEntityRenderMode( ent2 );

	// sort by distance
	if( ent1->model->type != mod_brush || rendermode1 != kRenderTransAlpha )
	{
		VectorAverage( ent1->model->mins, ent1->model->maxs, org );
		VectorAdd( ent1->origin, org, org );
		VectorSubtract( RI.vieworg, org, vecLen );
		dist1 = DotProduct( vecLen, vecLen );
	}
	else dist1 = 1000000000;

	if( ent2->model->type != mod_brush || rendermode2 != kRenderTransAlpha )
	{
		VectorAverage( ent2->model->mins, ent2->model->maxs, org );
		VectorAdd( ent2->origin, org, org );
		VectorSubtract( RI.vieworg, org, vecLen );
		dist2 = DotProduct( vecLen, vecLen );
	}
	else dist2 = 1000000000;

	if( dist1 > dist2 )
		return -1;
	if( dist1 < dist2 )
		return 1;

	// then sort by rendermode
	if( R_RankForRenderMode( rendermode1 ) > R_RankForRenderMode( rendermode2 ))
		return 1;
	if( R_RankForRenderMode( rendermode1 ) < R_RankForRenderMode( rendermode2 ))
		return -1;

	return 0;
}

/*
===============
R_WorldToScreen

Convert a given point from world into screen space
Returns true if we behind to screen
===============
*/
int R_WorldToScreen( const vec3_t point, vec3_t screen )
{
	matrix4x4	worldToScreen;
	qboolean	behind;
	float	w;

	if( !point || !screen )
		return true;

	Matrix4x4_Copy( worldToScreen, RI.worldviewProjectionMatrix );
	screen[0] = worldToScreen[0][0] * point[0] + worldToScreen[0][1] * point[1] + worldToScreen[0][2] * point[2] + worldToScreen[0][3];
	screen[1] = worldToScreen[1][0] * point[0] + worldToScreen[1][1] * point[1] + worldToScreen[1][2] * point[2] + worldToScreen[1][3];
	w = worldToScreen[3][0] * point[0] + worldToScreen[3][1] * point[1] + worldToScreen[3][2] * point[2] + worldToScreen[3][3];
	screen[2] = 0.0f; // just so we have something valid here

	if( w < 0.001f )
	{
		behind = true;
	}
	else
	{
		float invw = 1.0f / w;
		screen[0] *= invw;
		screen[1] *= invw;
		behind = false;
	}

	return behind;
}

/*
===============
R_ScreenToWorld

Convert a given point from screen into world space
===============
*/
void R_ScreenToWorld( const vec3_t screen, vec3_t point )
{
	matrix4x4	screenToWorld;
	float	w;

	if( !point || !screen )
		return;

	Matrix4x4_Invert_Full( screenToWorld, RI.worldviewProjectionMatrix );

	point[0] = screen[0] * screenToWorld[0][0] + screen[1] * screenToWorld[0][1] + screen[2] * screenToWorld[0][2] + screenToWorld[0][3];
	point[1] = screen[0] * screenToWorld[1][0] + screen[1] * screenToWorld[1][1] + screen[2] * screenToWorld[1][2] + screenToWorld[1][3];
	point[2] = screen[0] * screenToWorld[2][0] + screen[1] * screenToWorld[2][1] + screen[2] * screenToWorld[2][2] + screenToWorld[2][3];
	w = screen[0] * screenToWorld[3][0] + screen[1] * screenToWorld[3][1] + screen[2] * screenToWorld[3][2] + screenToWorld[3][3];
	if( w != 0.0f ) VectorScale( point, ( 1.0f / w ), point );
}

/*
===============
R_PushScene
===============
*/
void R_PushScene( void )
{
	if( tr.draw_stack_pos + 1 >= MAX_DRAW_STACK )
	{
		gEngfuncs.Host_Error( "draw stack overflow\n" );
		return;
	}

	// Menu model previews change RI too. EndFrame still needs the world camera,
	// sky and clipping state when it submits the accumulated ray-traced scene.
	r_scene_instances[tr.draw_stack_pos] = RI;
	++tr.draw_stack_pos;
	tr.draw_list = &tr.draw_stack[tr.draw_stack_pos];
}

/*
===============
R_PopScene
===============
*/
void R_PopScene( void )
{
	if( tr.draw_stack_pos <= 0 )
	{
		gEngfuncs.Host_Error( "draw stack underflow\n" );
		return;
	}
	--tr.draw_stack_pos;
	RI = r_scene_instances[tr.draw_stack_pos];
	tr.draw_list = &tr.draw_stack[tr.draw_stack_pos];
}

/*
===============
R_ClearScene
===============
*/
void R_ClearScene( void )
{
	tr.draw_list->num_solid_entities = 0;
	tr.draw_list->num_trans_entities = 0;
	tr.draw_list->num_beam_entities = 0;

	// clear the scene befor start new frame
	if( gEngfuncs.drawFuncs->R_ClearScene != NULL )
		gEngfuncs.drawFuncs->R_ClearScene();

}

/*
===============
R_AddEntity
===============
*/
qboolean R_AddEntity( struct cl_entity_s *clent, int type )
{
#if XASH_RAYTRACING
	#define INTERACTION_GLOW_MARKER_RMAIN      0x49000000
	#define INTERACTION_GLOW_MARKER_MASK_RMAIN 0xFF000000
#endif

	if( !r_drawentities->value )
		return false; // not allow to drawing

	if( !clent || !clent->model )
		return false; // if set to invisible, skip

	if( FBitSet( clent->curstate.effects, EF_NODRAW ))
		return false; // done

	if( !R_ModelOpaque( clent->curstate.rendermode ) && CL_FxBlend( clent ) <= 0 )
		return true; // invisible

#if XASH_RAYTRACING
	if( RT_CVAR_TO_BOOL( rt_interact_outline_debug ) &&
		( clent->curstate.iuser4 & INTERACTION_GLOW_MARKER_MASK_RMAIN ) ==
		INTERACTION_GLOW_MARKER_RMAIN )
	{
		static double s_nextInteractionQueueDebug = 0.0;
		if( gpGlobals->time >= s_nextInteractionQueueDebug ||
			gpGlobals->time + 2.0 < s_nextInteractionQueueDebug )
		{
			gEngfuncs.Con_Printf(
				"Interaction queue debug: entity=%d type=%d tag=0x%08X\n",
				clent->index, type, clent->curstate.iuser4 );
			s_nextInteractionQueueDebug = gpGlobals->time + 1.0;
		}
	}
#endif

	switch( type )
	{
	case ET_FRAGMENTED:
		r_stats.c_client_ents++;
		break;
	case ET_TEMPENTITY:
		r_stats.c_active_tents_count++;
		break;
	default: break;
	}

	if( R_OpaqueEntity( clent ))
	{
		// opaque
		if( tr.draw_list->num_solid_entities >= MAX_VISIBLE_PACKET )
			return false;

		tr.draw_list->solid_entities[tr.draw_list->num_solid_entities] = clent;
		tr.draw_list->num_solid_entities++;
	}
	else
	{
		// translucent
		if( tr.draw_list->num_trans_entities >= MAX_VISIBLE_PACKET )
			return false;

		tr.draw_list->trans_entities[tr.draw_list->num_trans_entities] = clent;
		tr.draw_list->num_trans_entities++;
	}

	return true;
}

/*
=============
R_Clear
=============
*/
static void R_Clear( int bitMask )
{
	int	bits;

	if( ENGINE_GET_PARM( PARM_DEV_OVERVIEW ))
		pglClearColor( 0.0f, 1.0f, 0.0f, 1.0f ); // green background (Valve rules)
	else pglClearColor( 0.5f, 0.5f, 0.5f, 1.0f );

	bits = GL_DEPTH_BUFFER_BIT;

	if( glState.stencilEnabled )
		bits |= GL_STENCIL_BUFFER_BIT;

	bits &= bitMask;

	pglClear( bits );

	// change ordering for overview
	if( RI.drawOrtho )
	{
		gldepthmin = 1.0f;
		gldepthmax = 0.0f;
	}
	else
	{
		gldepthmin = 0.0f;
		gldepthmax = 1.0f;
	}

	pglDepthFunc( GL_LEQUAL );
	pglDepthRange( gldepthmin, gldepthmax );
}

//=============================================================================
/*
===============
R_GetFarClip
===============
*/
static float R_GetFarClip( void )
{
	if( WORLDMODEL && RI.drawWorld )
		return MOVEVARS->zmax * 1.73f;
	return 2048.0f;
}

#if XASH_RAYTRACING
static float R_GetNearClip( void )
{
	// This also sets the primary ray's minimum distance, not just raster depth.
	// The old 4 units (10 cm) cut through camera-normalized ADS viewmodels.
	return 0.1f; // 2.5 mm at the RT world scale
}
#endif

/*
===============
R_SetupFrustum
===============
*/
void R_SetupFrustum( void )
{
	const ref_overview_t	*ov = gEngfuncs.GetOverviewParms();

	if( RP_NORMALPASS() && ( ENGINE_GET_PARM( PARM_WATER_LEVEL ) >= 3 ))
	{
		RI.fov_x = atan( tan( DEG2RAD( RI.fov_x ) / 2 ) * ( 0.97f + sin( gpGlobals->time * 1.5f ) * 0.03f )) * 2 / (M_PI_F / 180.0f);
		RI.fov_y = atan( tan( DEG2RAD( RI.fov_y ) / 2 ) * ( 1.03f - sin( gpGlobals->time * 1.5f ) * 0.03f )) * 2 / (M_PI_F / 180.0f);
	}

	// build the transformation matrix for the given view angles
	AngleVectors( RI.viewangles, RI.vforward, RI.vright, RI.vup );

	if( !r_lockfrustum->value )
	{
		VectorCopy( RI.vieworg, RI.cullorigin );
		VectorCopy( RI.vforward, RI.cull_vforward );
		VectorCopy( RI.vright, RI.cull_vright );
		VectorCopy( RI.vup, RI.cull_vup );
	}

	if( RI.drawOrtho )
		GL_FrustumInitOrtho( &RI.frustum, ov->xLeft, ov->xRight, ov->yTop, ov->yBottom, ov->zNear, ov->zFar );
	else GL_FrustumInitProj( &RI.frustum, 0.0f, R_GetFarClip(), RI.fov_x, RI.fov_y ); // NOTE: we ignore nearplane here (mirrors only)
}

/*
=============
R_SetupProjectionMatrix
=============
*/
static void R_SetupProjectionMatrix( matrix4x4 m )
{
	GLfloat	xMin, xMax, yMin, yMax, zNear, zFar;

	if( RI.drawOrtho )
	{
		const ref_overview_t *ov = gEngfuncs.GetOverviewParms();
		Matrix4x4_CreateOrtho( m, ov->xLeft, ov->xRight, ov->yTop, ov->yBottom, ov->zNear, ov->zFar );
		return;
	}

	RI.farClip = R_GetFarClip();

#if !XASH_RAYTRACING
	zNear = 4.0f;
#else
	zNear = R_GetNearClip();
#endif

	zFar = Q_max( 256.0f, RI.farClip );

	yMax = zNear * tan( RI.fov_y * M_PI_F / 360.0f );
	yMin = -yMax;

	xMax = zNear * tan( RI.fov_x * M_PI_F / 360.0f );
	xMin = -xMax;

	Matrix4x4_CreateProjection( m, xMax, xMin, yMax, yMin, zNear, zFar );
}

/*
=============
R_SetupModelviewMatrix
=============
*/
static void R_SetupModelviewMatrix( matrix4x4 m )
{
	Matrix4x4_CreateModelview( m );
	Matrix4x4_ConcatRotate( m, -RI.viewangles[2], 1, 0, 0 );
	Matrix4x4_ConcatRotate( m, -RI.viewangles[0], 0, 1, 0 );
	Matrix4x4_ConcatRotate( m, -RI.viewangles[1], 0, 0, 1 );
	Matrix4x4_ConcatTranslate( m, -RI.vieworg[0], -RI.vieworg[1], -RI.vieworg[2] );
}

/*
=============
R_LoadIdentity
=============
*/
void R_LoadIdentity( void )
{
	if( tr.modelviewIdentity ) return;

	Matrix4x4_LoadIdentity( RI.objectMatrix );
	Matrix4x4_Copy( RI.modelviewMatrix, RI.worldviewMatrix );

	pglMatrixMode( GL_MODELVIEW );
	GL_LoadMatrix( RI.modelviewMatrix );
	tr.modelviewIdentity = true;
}

/*
=============
R_RotateForEntity
=============
*/
void R_RotateForEntity( cl_entity_t *e )
{
	float	scale = 1.0f;

	if( e == gEngfuncs.GetEntityByIndex( 0 ) )
	{
		R_LoadIdentity();
		return;
	}

	if( e->model->type != mod_brush && e->curstate.scale > 0.0f )
		scale = e->curstate.scale;

	Matrix4x4_CreateFromEntity( RI.objectMatrix, e->angles, e->origin, scale );
	Matrix4x4_ConcatTransforms( RI.modelviewMatrix, RI.worldviewMatrix, RI.objectMatrix );

	pglMatrixMode( GL_MODELVIEW );
	GL_LoadMatrix( RI.modelviewMatrix );
	tr.modelviewIdentity = false;
}

/*
=============
R_TranslateForEntity
=============
*/
void R_TranslateForEntity( cl_entity_t *e )
{
	float	scale = 1.0f;

	if( e == gEngfuncs.GetEntityByIndex( 0 ) )
	{
		R_LoadIdentity();
		return;
	}

	if( e->model->type != mod_brush && e->curstate.scale > 0.0f )
		scale = e->curstate.scale;

	Matrix4x4_CreateFromEntity( RI.objectMatrix, vec3_origin, e->origin, scale );
	Matrix4x4_ConcatTransforms( RI.modelviewMatrix, RI.worldviewMatrix, RI.objectMatrix );

	pglMatrixMode( GL_MODELVIEW );
	GL_LoadMatrix( RI.modelviewMatrix );
	tr.modelviewIdentity = false;
}

/*
===============
R_FindViewLeaf
===============
*/
void R_FindViewLeaf( void )
{
	RI.oldviewleaf = RI.viewleaf;
	RI.viewleaf = gEngfuncs.Mod_PointInLeaf( RI.pvsorigin, WORLDMODEL->nodes );
}

/*
===============
R_SetupFrame
===============
*/
static void R_SetupFrame( void )
{
	// setup viewplane dist
	RI.viewplanedist = DotProduct( RI.vieworg, RI.vforward );

	// NOTE: this request is the fps-killer on some NVidia drivers
	glState.isFogEnabled = pglIsEnabled( GL_FOG );

	if( !gl_nosort->value )
	{
		// sort translucents entities by rendermode and distance
		qsort( tr.draw_list->trans_entities, tr.draw_list->num_trans_entities, sizeof( cl_entity_t* ), R_TransEntityCompare );
	}

	// current viewleaf
	if( RI.drawWorld )
	{
		RI.isSkyVisible = false; // unknown at this moment
		R_FindViewLeaf();
	}
}

/*
=============
R_SetupGL
=============
*/
void R_SetupGL( qboolean set_gl_state )
{
	R_SetupModelviewMatrix( RI.worldviewMatrix );
	R_SetupProjectionMatrix( RI.projectionMatrix );

	Matrix4x4_Concat( RI.worldviewProjectionMatrix, RI.projectionMatrix, RI.worldviewMatrix );

	if( !set_gl_state ) return;

	if( RP_NORMALPASS( ))
	{
		int	x, x2, y, y2;

		// set up viewport (main, playersetup)
		x = floor( RI.viewport[0] * gpGlobals->width / gpGlobals->width );
		x2 = ceil(( RI.viewport[0] + RI.viewport[2] ) * gpGlobals->width / gpGlobals->width );
		y = floor( gpGlobals->height - RI.viewport[1] * gpGlobals->height / gpGlobals->height );
		y2 = ceil( gpGlobals->height - ( RI.viewport[1] + RI.viewport[3] ) * gpGlobals->height / gpGlobals->height );

		pglViewport( x, y2, x2 - x, y - y2 );
	}
	else
	{
		// envpass, mirrorpass
		pglViewport( RI.viewport[0], RI.viewport[1], RI.viewport[2], RI.viewport[3] );
	}

	pglMatrixMode( GL_PROJECTION );
	GL_LoadMatrix( RI.projectionMatrix );

	pglMatrixMode( GL_MODELVIEW );
	GL_LoadMatrix( RI.worldviewMatrix );

	if( FBitSet( RI.params, RP_CLIPPLANE ))
	{
		GLdouble	clip[4];
		mplane_t	*p = &RI.clipPlane;

		clip[0] = p->normal[0];
		clip[1] = p->normal[1];
		clip[2] = p->normal[2];
		clip[3] = -p->dist;

		pglClipPlane( GL_CLIP_PLANE0, clip );
		pglEnable( GL_CLIP_PLANE0 );
	}

	GL_Cull( GL_FRONT );

	pglDisable( GL_BLEND );
	pglDisable( GL_ALPHA_TEST );
	pglColor4f( 1.0f, 1.0f, 1.0f, 1.0f );
}

/*
=============
R_EndGL
=============
*/
static void R_EndGL( void )
{
	if( RI.params & RP_CLIPPLANE )
		pglDisable( GL_CLIP_PLANE0 );
}

/*
=============
R_RecursiveFindWaterTexture

using to find source waterleaf with
watertexture to grab fog values from it
=============
*/
static gl_texture_t *R_RecursiveFindWaterTexture( const mnode_t *node, const mnode_t *ignore, qboolean down )
{
	gl_texture_t *tex = NULL;

	// assure the initial node is not null
	// we could check it here, but we would rather check it
	// outside the call to get rid of one additional recursion level
	Assert( node != NULL );

	// ignore solid nodes
	if( node->contents == CONTENTS_SOLID )
		return NULL;

	if( node->contents < 0 )
	{
		mleaf_t		*pleaf;
		msurface_t	**mark;
		int		i, c;

		// ignore non-liquid leaves
		if( node->contents != CONTENTS_WATER && node->contents != CONTENTS_LAVA && node->contents != CONTENTS_SLIME )
			 return NULL;

		// find texture
		pleaf = (mleaf_t *)node;
		mark = pleaf->firstmarksurface;
		c = pleaf->nummarksurfaces;

		for( i = 0; i < c; i++, mark++ )
		{
			if( (*mark)->flags & SURF_DRAWTURB && (*mark)->texinfo && (*mark)->texinfo->texture )
				return R_GetTexture( (*mark)->texinfo->texture->gl_texturenum );
		}

		// texture not found
		return NULL;
	}

	// this is a regular node
	// traverse children
	if( node->children[0] && ( node->children[0] != ignore ))
	{
		tex = R_RecursiveFindWaterTexture( node->children[0], node, true );
		if( tex ) return tex;
	}

	if( node->children[1] && ( node->children[1] != ignore ))
	{
		tex = R_RecursiveFindWaterTexture( node->children[1], node, true );
		if( tex )	return tex;
	}

	// for down recursion, return immediately
	if( down ) return NULL;

	// texture not found, step up if any
	if( node->parent )
		return R_RecursiveFindWaterTexture( node->parent, node, false );

	// top-level node, bail out
	return NULL;
}

/*
=============
R_CheckFog

check for underwater fog
Using backward recursion to find waterline leaf
from underwater leaf (idea: XaeroX)
=============
*/
static void R_CheckFog( void )
{
	cl_entity_t	*ent;
	gl_texture_t	*tex;
	int		i, cnt, count;

	// quake global fog
	if( ENGINE_GET_PARM( PARM_QUAKE_COMPATIBLE ))
	{
		if( !MOVEVARS->fog_settings )
		{
			if( pglIsEnabled( GL_FOG ))
				pglDisable( GL_FOG );
			RI.fogEnabled = false;
			return;
		}

		// quake-style global fog
		RI.fogColor[0] = ((MOVEVARS->fog_settings & 0xFF000000) >> 24) / 255.0f;
		RI.fogColor[1] = ((MOVEVARS->fog_settings & 0xFF0000) >> 16) / 255.0f;
		RI.fogColor[2] = ((MOVEVARS->fog_settings & 0xFF00) >> 8) / 255.0f;
		RI.fogDensity = ((MOVEVARS->fog_settings & 0xFF) / 255.0f) * 0.01f;
		RI.fogStart = RI.fogEnd = 0.0f;
		RI.fogColor[3] = 1.0f;
		RI.fogCustom = false;
		RI.fogEnabled = true;
		RI.fogSkybox = true;
		return;
	}

	RI.fogEnabled = false;

	if( RI.onlyClientDraw || ENGINE_GET_PARM( PARM_WATER_LEVEL ) < 3 || !RI.drawWorld || !RI.viewleaf )
	{
		if( RI.cached_waterlevel == 3 )
		{
			// in some cases waterlevel jumps from 3 to 1. Catch it
			RI.cached_waterlevel = ENGINE_GET_PARM( PARM_WATER_LEVEL );
			RI.cached_contents = CONTENTS_EMPTY;
			if( !RI.fogCustom )
			{
				glState.isFogEnabled = false;
				pglDisable( GL_FOG );
			}
		}
		return;
	}

	ent = gEngfuncs.CL_GetWaterEntity( RI.vieworg );
	if( ent && ent->model && ent->model->type == mod_brush && ent->curstate.skin < 0 )
		cnt = ent->curstate.skin;
	else cnt = RI.viewleaf->contents;

	RI.cached_waterlevel = ENGINE_GET_PARM( PARM_WATER_LEVEL );

	if( !IsLiquidContents( RI.cached_contents ) && IsLiquidContents( cnt ))
	{
		tex = NULL;

		// check for water texture
		if( ent && ent->model && ent->model->type == mod_brush )
		{
			msurface_t	*surf;

			count = ent->model->nummodelsurfaces;

			for( i = 0, surf = &ent->model->surfaces[ent->model->firstmodelsurface]; i < count; i++, surf++ )
			{
				if( surf->flags & SURF_DRAWTURB && surf->texinfo && surf->texinfo->texture )
				{
					tex = R_GetTexture( surf->texinfo->texture->gl_texturenum );
					RI.cached_contents = ent->curstate.skin;
					break;
				}
			}
		}
		else
		{
			tex = R_RecursiveFindWaterTexture( RI.viewleaf->parent, NULL, false );
			if( tex ) RI.cached_contents = RI.viewleaf->contents;
		}

		if( !tex ) return;	// no valid fogs

		// copy fog params
		RI.fogColor[0] = tex->fogParams[0] / 255.0f;
		RI.fogColor[1] = tex->fogParams[1] / 255.0f;
		RI.fogColor[2] = tex->fogParams[2] / 255.0f;
		RI.fogDensity = tex->fogParams[3] * 0.000025f;
		RI.fogStart = RI.fogEnd = 0.0f;
		RI.fogColor[3] = 1.0f;
		RI.fogCustom = false;
		RI.fogEnabled = true;
		RI.fogSkybox = true;
	}
	else
	{
		RI.fogCustom = false;
		RI.fogEnabled = true;
		RI.fogSkybox = true;
	}
}

/*
=============
R_CheckGLFog

special condition for Spirit 1.9
that used direct calls of glFog-functions
=============
*/
static void R_CheckGLFog( void )
{
#ifdef HACKS_RELATED_HLMODS
	if(( !RI.fogEnabled && !RI.fogCustom ) && pglIsEnabled( GL_FOG ) && VectorIsNull( RI.fogColor ))
	{
		// fill the fog color from GL-state machine
		pglGetFloatv( GL_FOG_COLOR, RI.fogColor );
		RI.fogSkybox = true;
	}
#endif
}

/*
=============
R_DrawFog

=============
*/
void R_DrawFog( void )
{
	if( !RI.fogEnabled ) return;

	pglEnable( GL_FOG );
	if( ENGINE_GET_PARM( PARM_QUAKE_COMPATIBLE ))
		pglFogi( GL_FOG_MODE, GL_EXP2 );
	else pglFogi( GL_FOG_MODE, GL_EXP );
	pglFogf( GL_FOG_DENSITY, RI.fogDensity );
	pglFogfv( GL_FOG_COLOR, RI.fogColor );
	pglHint( GL_FOG_HINT, GL_NICEST );
}

// r_list: one line for each solid object of the next frame, with what drawing it costs
static qboolean	r_list_costs;

void R_List_f( void )
{
	r_list_costs = true;
}

static void R_ListCost( const cl_entity_t *ent, double seconds )
{
	vec3_t	away;

	VectorSubtract( ent->origin, RI.vieworg, away );
	if( ent->model->type == mod_brush ) VectorClear( away );
	gEngfuncs.Con_Printf( "DRAWN %.3f ms %i %s away %.0f ragdoll %i prop %i\n", seconds * 1000.0, ent->index, ent->model->name, VectorLength( away ),
		ent->curstate.iuser4 == 19780 ? ent->curstate.iuser3 : 0, ent->curstate.iuser4 == 19781 || ent->curstate.iuser4 == 19782 );
}

/*
=============
R_DrawEntitiesOnList
=============
*/
void R_DrawEntitiesOnList( void )
{
	int	i;
	const qboolean	list = r_list_costs;
	double	began;

	tr.blend = 1.0f;
	GL_CheckForErrors();

	// first draw solid entities
	for( i = 0; i < tr.draw_list->num_solid_entities && !RI.onlyClientDraw; i++ )
	{
		RI.currententity = tr.draw_list->solid_entities[i];
		RI.currentmodel = RI.currententity->model;

		Assert( RI.currententity != NULL );
		Assert( RI.currentmodel != NULL );

		began = list ? gEngfuncs.pfnTime() : 0.0;
		switch( RI.currentmodel->type )
		{
		case mod_brush:
			R_DrawBrushModel( RI.currententity );
			break;
		case mod_alias:
			R_DrawAliasModel( RI.currententity );
			break;
		case mod_studio:
			R_DrawStudioModel( RI.currententity );
			break;
		default:
			break;
		}
		if( list ) R_ListCost( RI.currententity, gEngfuncs.pfnTime() - began );
	}
	r_list_costs = false;

	GL_CheckForErrors();

	// quake-specific feature
	R_DrawAlphaTextureChains();

	GL_CheckForErrors();

	// draw sprites seperately, because of alpha blending
	for( i = 0; i < tr.draw_list->num_solid_entities && !RI.onlyClientDraw; i++ )
	{
		RI.currententity = tr.draw_list->solid_entities[i];
		RI.currentmodel = RI.currententity->model;

		Assert( RI.currententity != NULL );
		Assert( RI.currentmodel != NULL );

		switch( RI.currentmodel->type )
		{
		case mod_sprite:
			R_DrawSpriteModel( RI.currententity );
			break;
		}
	}

	GL_CheckForErrors();

	if( !RI.onlyClientDraw )
	{
		gEngfuncs.CL_DrawEFX( tr.frametime, false );
	}

	GL_CheckForErrors();

	if( RI.drawWorld )
		gEngfuncs.pfnDrawNormalTriangles();

	GL_CheckForErrors();

	// then draw translucent entities
	for( i = 0; i < tr.draw_list->num_trans_entities && !RI.onlyClientDraw; i++ )
	{
		RI.currententity = tr.draw_list->trans_entities[i];
		RI.currentmodel = RI.currententity->model;

		// handle studiomodels with custom rendermodes on texture
		if( RI.currententity->curstate.rendermode != kRenderNormal )
			tr.blend = CL_FxBlend( RI.currententity ) / 255.0f;
		else tr.blend = 1.0f; // draw as solid but sorted by distance

		if( tr.blend <= 0.0f ) continue;

		Assert( RI.currententity != NULL );
		Assert( RI.currentmodel != NULL );

		switch( RI.currentmodel->type )
		{
		case mod_brush:
			R_DrawBrushModel( RI.currententity );
			break;
		case mod_alias:
			R_DrawAliasModel( RI.currententity );
			break;
		case mod_studio:
			R_DrawStudioModel( RI.currententity );
			break;
		case mod_sprite:
			R_DrawSpriteModel( RI.currententity );
			break;
		default:
			break;
		}
	}

	GL_CheckForErrors();

	if( RI.drawWorld )
	{
		pglTexEnvi( GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE );
#if XASH_RAYTRACING
		// client effects (weapon fx) are camera-facing cards: rasterize them
		rt_state.curIsRasterized = true;
#endif
		gEngfuncs.pfnDrawTransparentTriangles ();
#if XASH_RAYTRACING
		rt_state.curIsRasterized = false;
#endif
	}

	GL_CheckForErrors();

	if( !RI.onlyClientDraw )
	{
		R_AllowFog( false );
		gEngfuncs.CL_DrawEFX( tr.frametime, true );
		R_AllowFog( true );
	}

	GL_CheckForErrors();

	pglDisable( GL_BLEND );	// Trinity Render issues

	if( !RI.onlyClientDraw )
		R_DrawViewModel();
	gEngfuncs.CL_ExtraUpdate();

	GL_CheckForErrors();
}

#if XASH_RAYTRACING
static byte     rt_studio_pvs[(MAX_MAP_LEAFS + 7) / 8];
static qboolean rt_studio_pvs_valid;

static void RT_UpdateStudioPVS( void )
{
	rt_studio_pvs_valid = false;
	if( !RI.drawWorld || !WORLDMODEL || !WORLDMODEL->visdata || !RT_CVAR_TO_BOOL( rt_cull_distant_studio ))
		return;
	if( gEngfuncs.R_FatPVS( RI.vieworg, 256.0f, rt_studio_pvs, false, false ) > 0 )
		rt_studio_pvs_valid = true;
}

qboolean RT_IsStudioEntityCulled( const cl_entity_t *e )
{
	vec3_t mins, maxs;
	float  dx, dy, dz;

	if( !rt_studio_pvs_valid || !e || !e->model )
		return false;
	if( !RI.drawWorld || FBitSet( RI.params, RP_ENVVIEW ))
		return false;
	if( e == gEngfuncs.GetViewModel() || RP_LOCALCLIENT( e ))
		return false;
	if( e->curstate.movetype == MOVETYPE_FOLLOW )
		return false;

	dx = e->origin[0] - RI.vieworg[0];
	dy = e->origin[1] - RI.vieworg[1];
	dz = e->origin[2] - RI.vieworg[2];
	// Always keep nearby entities regardless of BSP PVS (doors, glass, nearby shadows/reflections)
	if( dx * dx + dy * dy + dz * dz <= 1024.0f * 1024.0f )
		return false;

	if( !VectorIsNull( e->model->mins ) || !VectorIsNull( e->model->maxs ))
	{
		VectorAdd( e->origin, e->model->mins, mins );
		VectorAdd( e->origin, e->model->maxs, maxs );
		mins[0] -= 64.0f; mins[1] -= 64.0f; mins[2] -= 64.0f;
		maxs[0] += 64.0f; maxs[1] += 64.0f; maxs[2] += 64.0f;
	}
	else
	{
		mins[0] = e->origin[0] - 96.0f; mins[1] = e->origin[1] - 96.0f; mins[2] = e->origin[2] - 96.0f;
		maxs[0] = e->origin[0] + 96.0f; maxs[1] = e->origin[1] + 96.0f; maxs[2] = e->origin[2] + 96.0f;
	}

	return !gEngfuncs.Mod_BoxVisible( mins, maxs, rt_studio_pvs );
}

qboolean RT_IsBoxOutsideFatPVS( const vec3_t mins, const vec3_t maxs )
{
	vec3_t pmins, pmaxs;
	float  cx, cy, cz, dx, dy, dz;

	if( !rt_studio_pvs_valid || !RI.drawWorld || FBitSet( RI.params, RP_ENVVIEW ))
		return false;

	cx = bound( mins[0], RI.vieworg[0], maxs[0] );
	cy = bound( mins[1], RI.vieworg[1], maxs[1] );
	cz = bound( mins[2], RI.vieworg[2], maxs[2] );
	dx = cx - RI.vieworg[0];
	dy = cy - RI.vieworg[1];
	dz = cz - RI.vieworg[2];
	if( dx * dx + dy * dy + dz * dz <= 1024.0f * 1024.0f )
		return false;

	pmins[0] = mins[0] - 64.0f; pmins[1] = mins[1] - 64.0f; pmins[2] = mins[2] - 64.0f;
	pmaxs[0] = maxs[0] + 64.0f; pmaxs[1] = maxs[1] + 64.0f; pmaxs[2] = maxs[2] + 64.0f;
	return !gEngfuncs.Mod_BoxVisible( pmins, pmaxs, rt_studio_pvs );
}
#endif

/*
================
R_RenderScene

R_SetupRefParams must be called right before
================
*/
void R_RenderScene( void )
{
	if( !WORLDMODEL && RI.drawWorld )
		gEngfuncs.Host_Error( "R_RenderView: NULL worldmodel\n" );

	// frametime is valid only for normal pass
	if( RP_NORMALPASS( ))
		tr.frametime = gpGlobals->time -   gpGlobals->oldtime;
	else tr.frametime = 0.0;

	// begin a new frame
	tr.framecount++;

	R_PushDlights();

	R_SetupFrustum();
	R_SetupFrame();
	R_SetupGL( true );
	R_Clear( ~0 );

	R_MarkLeaves();
#if XASH_RAYTRACING
	RT_UpdateStudioPVS();
#endif
	R_DrawFog ();

	R_CheckGLFog();
	R_DrawWorld();
	R_CheckFog();

	gEngfuncs.CL_ExtraUpdate ();	// don't let sound get messed up if going slow

	R_DrawEntitiesOnList();

	R_DrawWaterSurfaces();

	R_EndGL();
}

/*
===============
R_CheckGamma
===============
*/
void R_CheckGamma( void )
{
	if( gEngfuncs.R_DoResetGamma( ))
	{
		// paranoia cubemaps uses this
		gEngfuncs.BuildGammaTable( 1.8f, 0.0f );

		// paranoia cubemap rendering
		if( gEngfuncs.drawFuncs->GL_BuildLightmaps )
			gEngfuncs.drawFuncs->GL_BuildLightmaps( );
	}
	else if( FBitSet( vid_gamma->flags, FCVAR_CHANGED ) || FBitSet( vid_brightness->flags, FCVAR_CHANGED ))
	{
		gEngfuncs.BuildGammaTable( vid_gamma->value, vid_brightness->value );
		glConfig.softwareGammaUpdate = true;
		GL_RebuildLightmaps();
		glConfig.softwareGammaUpdate = false;
	}
}

#if XASH_RAYTRACING
extern const float* rt_portal_posteffect_position;

static qboolean RT_IsPortalPosteffectActive()
{
    if( rt_portal_posteffect_position != NULL )
    {
        const float threshold = METRIC_TO_QUAKEUNIT( 2.0f );

        return VectorDistance2( rt_portal_posteffect_position, RI.vieworg ) < threshold * threshold;
    }

    return false;
}

static float RT_LerpAlpha( float a, float b, float lerp )
{
    float r = a + bound( 0.0f, lerp, 1.0f ) * ( b - a );

	r = powf( r, 2.2f );
    return bound( 0.0f, r, 1.0f );
}

static const char* RT_TryUploadChapterIntroTexture()
{
    static char tex[ 256 ]                      = "";
    static char tex_prev[ RT_ARRAYSIZE( tex ) ] = "";

    const char* chaptername = CVAR_TO_STR( rt_cvars._rt_chapter );
    if( !chaptername )
    {
        if( Q_strlen( tex_prev ) > 0 )
        {
            RgResult r = rgMarkOriginalTextureAsDeleted( rg_instance, tex_prev );
            RG_CHECK( r );

            tex_prev[ 0 ] = '\0';
        }

        return NULL;
    }

	Q_strncpy( tex, "resource/ch/", RT_ARRAYSIZE( tex ) );
    Q_strncat( tex, chaptername, RT_ARRAYSIZE( tex ) - RT_ARRAYSIZE( "resource/ch/" ) - 1 );

	// same as previous
    if( Q_strncmp( tex, tex_prev, RT_ARRAYSIZE( tex ) ) == 0 )
    {
        return tex;
    }

    {
        RgResult r = rgMarkOriginalTextureAsDeleted( rg_instance, tex_prev );
        RG_CHECK( r );
    }
    {
        const uint32_t pix = 0xFF000000;

        RgOriginalTextureInfo info = {
            .pTextureName = tex,
            .pPixels      = &pix,
            .size         = { 1, 1 },
            .filter       = RG_SAMPLER_FILTER_LINEAR,
            .addressModeU = RG_SAMPLER_ADDRESS_MODE_CLAMP,
            .addressModeV = RG_SAMPLER_ADDRESS_MODE_CLAMP,
        };
        RgResult r = rgProvideOriginalTexture( rg_instance, &info );
        RG_CHECK( r );
    }

    Q_strncpy( tex_prev, tex, RT_ARRAYSIZE( tex ) );
    return tex;
}

static float rt_chaptertime_start     = -1;
static float rt_chaptertime_beginfade = -1;
static float rt_chaptertime_end       = -1;
void RT_ResetChapterLogo( void )
{
    rt_chaptertime_start     = -1;
    rt_chaptertime_beginfade = -1;
    rt_chaptertime_end       = -1;
}

static void RT_TryDrawCustomChapterIntro()
{
    const char* texname = RT_TryUploadChapterIntroTexture();

    if( !texname )
    {
        return;
    }
	
    const float duration_solid   = 3.0f;
    const float duration_fadeout = 2.0f;
    Assert( duration_fadeout > 0 );
    const float background_opacity = 0.3f;
	
    if( RT_CVAR_TO_BOOL( _rt_chaptershow ) )
    {
        rt_chaptertime_start     = gpGlobals->time;
        rt_chaptertime_beginfade = rt_chaptertime_start + duration_solid;
        rt_chaptertime_end       = rt_chaptertime_start + duration_solid + duration_fadeout;

		gEngfuncs.Cvar_Set( rt_cvars._rt_chaptershow->name, "0" );
    }

    float curtime = gpGlobals->time;

    if( curtime < rt_chaptertime_start )
    {
        return;
    }

	if( curtime > rt_chaptertime_end )
    {
        RT_ResetChapterLogo();
        return;
    }

    float alpha = RT_LerpAlpha(
        1.0f, 0.0f, Q_max( 0, curtime - rt_chaptertime_beginfade ) / duration_fadeout );

    if( alpha < 1.0f / 255.0f )
    {
        return;
    }

    static const uint32_t indices[] = { 0, 1, 2, 2, 3, 0 };

    static const RgPrimitiveVertex verts_fullscreen[] = {
        { .position = { -1, +1, 0 }, .texCoord = { 0, 1 }, .color = 0xFFFFFFFF },
        { .position = { -1, -1, 0 }, .texCoord = { 0, 0 }, .color = 0xFFFFFFFF },
        { .position = { +1, -1, 0 }, .texCoord = { 1, 0 }, .color = 0xFFFFFFFF },
        { .position = { +1, +1, 0 }, .texCoord = { 1, 1 }, .color = 0xFFFFFFFF },
    };

    RgPrimitiveVertex verts_16by9[] = {
        { .position = { 0 }, .texCoord = { 0, 1 }, .color = 0xFFFFFFFF },
        { .position = { 0 }, .texCoord = { 0, 0 }, .color = 0xFFFFFFFF },
        { .position = { 0 }, .texCoord = { 1, 0 }, .color = 0xFFFFFFFF },
        { .position = { 0 }, .texCoord = { 1, 1 }, .color = 0xFFFFFFFF },
    };

    {
        float xwin = ( float )gpGlobals->width / ( float )gpGlobals->height;
        float ximg = 16.0f / 9.0f;
		
		float tx, ty;

        if( ximg < xwin )
        {
            tx = ximg / xwin;
            ty = 1.0f;
        }
        else
        {
            tx = 1.0f;
            ty = xwin / ximg;
        }

		VectorSet( verts_16by9[ 0 ].position, -tx, +ty, 0 );
        VectorSet( verts_16by9[ 1 ].position, -tx, -ty, 0 );
		VectorSet( verts_16by9[ 2 ].position, +tx, -ty, 0 );
		VectorSet( verts_16by9[ 3 ].position, +tx, +ty, 0 );
    }

    // background
    {
        RgMeshPrimitiveInfo prim = {
            .pPrimitiveNameInMesh = NULL,
            .primitiveIndexInMesh = 0,
            .flags                = RG_MESH_PRIMITIVE_TRANSLUCENT,
            .pVertices            = verts_fullscreen,
            .vertexCount          = RT_ARRAYSIZE( verts_fullscreen ),
            .pIndices             = indices,
            .indexCount           = RT_ARRAYSIZE( indices ),
            .pTextureName         = NULL,
            .textureFrame         = 0,
            .color       = rgUtilPackColorFloat4D( 0.0f, 0.0f, 0.0f, alpha * background_opacity ),
            .emissive    = 0,
            .pEditorInfo = NULL,
        };
        RgResult r = rgUploadNonWorldPrimitive( rg_instance, &prim, matrix4x4_identity, NULL );
        RG_CHECK( r );
    }
    // text
    {
        RgMeshPrimitiveInfo prim = {
            .pPrimitiveNameInMesh = NULL,
            .primitiveIndexInMesh = 0,
            .flags                = RG_MESH_PRIMITIVE_TRANSLUCENT,
            .pVertices            = verts_16by9,
            .vertexCount          = RT_ARRAYSIZE( verts_16by9 ),
            .pIndices             = indices,
            .indexCount           = RT_ARRAYSIZE( indices ),
            .pTextureName         = texname,
            .textureFrame         = 0,
            .color                = rgUtilPackColorFloat4D( 1.0f, 1.0f, 1.0f, alpha ),
            .emissive             = 0,
            .pEditorInfo          = NULL,
        };

        RgResult r = rgUploadNonWorldPrimitive( rg_instance, &prim, matrix4x4_identity, NULL );
        RG_CHECK( r );
    }
}
#endif

/*
===============
R_BeginFrame
===============
*/
double r_prof_frameStart;
void R_BeginFrame( qboolean clearScene )
{
	r_prof_frameStart = r_prof_on ? R_ProfNow() : 0.0;
	glConfig.softwareGammaUpdate = false;	// in case of possible fails

	if(( gl_clear->value || ENGINE_GET_PARM( PARM_DEV_OVERVIEW )) &&
		clearScene && ENGINE_GET_PARM( PARM_CONNSTATE ) != ca_cinematic )
	{
		pglClear( GL_COLOR_BUFFER_BIT );
	}

	R_CheckGamma();

	R_Set2DMode( true );

	// draw buffer stuff
	pglDrawBuffer( GL_BACK );

#if XASH_RAYTRACING

    if( RT_CVAR_TO_BOOL( rt_forcecvars ) )
    {
		// CVAR_TO_BOOL but without NULL check
    #define TO_BOOL( x ) ( ( ( x )->value != 0.0f ) ? true : false )

        // if classic present, use slower pipeline;
        // hybrid lighting from lightmaps needs them built too
        if( RT_CVAR_TO_FLOAT( rt_classic ) > 0.01f || RT_HybridWantsLightmaps() )
        {
            if( CVAR_TO_BOOL( r_fullbright ) )
            {
                // disable fullbright
                gEngfuncs.Cvar_Set( r_fullbright->name, "0" );
            }
        }
        else
        {
            if( !TO_BOOL( r_fullbright ) )
            {
                // enable fullbright to reduce CPU-side calculations
                gEngfuncs.Cvar_Set( r_fullbright->name, "1" );
            }
        }

        // dynamic lightmaps not supported
        if( CVAR_TO_BOOL( r_dynamic ) )
        {
            gEngfuncs.Cvar_Set( r_dynamic->name, "0" );
        }
        // always disable culling / PVS
        if( !TO_BOOL( r_nocull ) )
        {
            gEngfuncs.Cvar_Set( r_nocull->name, "1" );
        }
        if( !TO_BOOL( r_novis ) )
        {
            gEngfuncs.Cvar_Set( r_novis->name, "1" );
        }

    #undef TO_BOOL
    }

    {
        char mapname_storage[ 64 ] = "";
        const char* mapname = WORLDMODEL ? RT_MapName( mapname_storage, sizeof( mapname_storage ) ) : NULL;

		RgStartFrameInfo info = {
            .pMapName               = mapname,
            .ignoreExternalGeometry = RT_CVAR_TO_FLOAT( rt_classic ) > 0.5f || RT_HybridWantsLightmaps(),
        };

        RgResult r = rgStartFrame( rg_instance, &info );
        RG_CHECK( r );
    }
#endif

	// update texture parameters
	if( FBitSet( gl_texture_nearest->flags|gl_lightmap_nearest->flags|gl_texture_anisotropy->flags|gl_texture_lodbias->flags, FCVAR_CHANGED ))
		R_SetTextureParameters();

	gEngfuncs.CL_ExtraUpdate ();
}

#if XASH_RAYTRACING
/*
===============
Benchmark harness (rt_bench_*)

A renderer-side camera override plus GPU timing / capture requests forwarded
to RayTracedGL1. Driven by tools/Bench.ps1 through console scripts.
===============
*/
static struct
{
	qboolean cameraActive;
	vec3_t   origin;
	vec3_t   angles;
	float    panAmplitude; // degrees of yaw, triangle wave around 'angles'
	int      panPeriod;    // frames per full sweep
	int      panFrame;
	float    strafeAmplitude; // units along the camera's right vector, triangle wave
	int      strafePeriod;
} rt_bench;

// triangle wave in [-1, 1] starting at 0, constant speed between turns
static float RT_BenchTriangle( int period )
{
	float t = (float)( rt_bench.panFrame % period ) / (float)period;
	return t < 0.25f ? t * 4.0f : ( t < 0.75f ? 2.0f - t * 4.0f : t * 4.0f - 4.0f );
}

static float RT_BenchPanOffset( void )
{
	if( rt_bench.panPeriod <= 0 || rt_bench.panAmplitude == 0.0f )
		return 0.0f;
	return RT_BenchTriangle( rt_bench.panPeriod ) * rt_bench.panAmplitude;
}

static float RT_BenchStrafeOffset( void )
{
	if( rt_bench.strafePeriod <= 0 || rt_bench.strafeAmplitude == 0.0f )
		return 0.0f;
	return RT_BenchTriangle( rt_bench.strafePeriod ) * rt_bench.strafeAmplitude;
}

// sideways camera translation: reflections have their own parallax, unlike yaw panning
static void RT_BenchStrafe_f( void )
{
	if( gEngfuncs.Cmd_Argc() != 3 )
	{
		gEngfuncs.Con_Printf( "Usage: rt_bench_strafe <amplitude units> <period frames> (0 0 - stop)\n" );
		return;
	}
	rt_bench.strafeAmplitude = Q_atof( gEngfuncs.Cmd_Argv( 1 ));
	rt_bench.strafePeriod    = Q_atoi( gEngfuncs.Cmd_Argv( 2 ));
	rt_bench.panFrame        = 0;
}

static void RT_BenchPan_f( void )
{
	if( gEngfuncs.Cmd_Argc() != 3 )
	{
		gEngfuncs.Con_Printf( "Usage: rt_bench_pan <amplitude degrees> <period frames> (0 0 - stop)\n" );
		return;
	}
	rt_bench.panAmplitude = Q_atof( gEngfuncs.Cmd_Argv( 1 ));
	rt_bench.panPeriod    = Q_atoi( gEngfuncs.Cmd_Argv( 2 ));
	rt_bench.panFrame     = 0;
}

static void RT_BenchCamera_f( void )
{
	if( gEngfuncs.Cmd_Argc() == 2 && !Q_stricmp( gEngfuncs.Cmd_Argv( 1 ), "off" ))
	{
		rt_bench.cameraActive = false;
		return;
	}
	if( gEngfuncs.Cmd_Argc() != 7 )
	{
		gEngfuncs.Con_Printf( "Usage: rt_bench_camera <x> <y> <z> <pitch> <yaw> <roll> | off\n" );
		return;
	}
	for( int i = 0; i < 3; i++ )
	{
		rt_bench.origin[i] = Q_atof( gEngfuncs.Cmd_Argv( 1 + i ));
		rt_bench.angles[i] = Q_atof( gEngfuncs.Cmd_Argv( 4 + i ));
	}
	rt_bench.cameraActive = true;
}

static void RT_BenchWhere_f( void )
{
	gEngfuncs.Con_Printf( "rt_bench_camera %.1f %.1f %.1f %.1f %.1f %.1f\n",
		RI.vieworg[0], RI.vieworg[1], RI.vieworg[2],
		RI.viewangles[0], RI.viewangles[1], RI.viewangles[2] );
}

static const char *RT_BenchMapName( void )
{
	static char name[64];
	const char *n = WORLDMODEL ? WORLDMODEL->name : "";
	if( !Q_strncmp( n, "maps/", 5 )) n += 5;
	Q_strncpy( name, n, sizeof( name ));
	char *e = Q_strstr( name, ".bsp" );
	if( e ) *e = '\0';
	return name;
}

static void RT_BenchBegin_f( void )
{
	if( rg_instance )
		rgUtilBenchmarkBegin( rg_instance, gEngfuncs.Cmd_Argc() > 1 ? gEngfuncs.Cmd_Argv( 1 ) : "bench" );
}

static void RT_BenchEnd_f( void )
{
	if( gEngfuncs.Cmd_Argc() < 2 )
	{
		gEngfuncs.Con_Printf( "Usage: rt_bench_end <csv path> [config]\n" );
		return;
	}
	if( rg_instance )
		rgUtilBenchmarkEnd( rg_instance, gEngfuncs.Cmd_Argv( 1 ), RT_BenchMapName(),
			gEngfuncs.Cmd_Argc() > 2 ? gEngfuncs.Cmd_Argv( 2 ) : "" );
}

static void RT_BenchCapture_f( void )
{
	if( gEngfuncs.Cmd_Argc() != 2 )
	{
		gEngfuncs.Con_Printf( "Usage: rt_bench_capture <png path>\n" );
		return;
	}
	if( rg_instance )
		rgUtilRequestCapture( rg_instance, gEngfuncs.Cmd_Argv( 1 ));
}

/*
	rt_snapshot [note]: a playtest report of the current view, so a spot can be revisited
	exactly (rt_bench_camera, bench/spots.json):
	  HungerRedux/snapshots/<map>_<date>_<time>.png  the next composed frame
	  HungerRedux/snapshots/<map>_<date>_<time>.txt  map, camera, player, note, all renderer cvars
	  HungerRedux/snapshots/index.txt                one line per snapshot
*/
// the screenshot is taken once the console and menus are closed (and the console has
// had time to slide away), so the report shows the view instead of the console
static char rt_snapshot_png[300];
static int  rt_snapshot_wait;

static void RT_SnapshotFrame( void )
{
	if( !rt_snapshot_png[0] || !rg_instance )
		return;
	// single player pauses while the console or a menu is open: wait until the game
	// time has been running for a while (the console has slid away by then)
	static double last;
	const double  t = gpGlobals->time;
	if( t == last )
	{
		rt_snapshot_wait = 0;
		return;
	}
	last = t;
	if( ++rt_snapshot_wait < 20 )
		return;
	rgUtilRequestCapture( rg_instance, rt_snapshot_png );
	gEngfuncs.Con_Printf( "rt_snapshot: screenshot %s\n", rt_snapshot_png );
	rt_snapshot_png[0] = 0;
	rt_snapshot_wait   = 0;
}

static void RT_WriteCvars( FILE *f )
{
	fprintf( f, "\n// renderer cvars\n" );
#define RT_SNAPSHOT_CVAR( name, ... ) \
	if( rt_cvars.name ) fprintf( f, "%s \"%s\"\n", #name, rt_cvars.name->string );
	RT_CVAR_LIST( RT_SNAPSHOT_CVAR, RT_SNAPSHOT_CVAR )
#undef RT_SNAPSHOT_CVAR
}

// the settings of the renderer, for a bug report
static void RT_SnapshotFacts_f( void )
{
	FILE *f = gEngfuncs.Cmd_Argc() == 2 ? fopen( gEngfuncs.Cmd_Argv( 1 ), "w" ) : NULL;
	if( !f )
	{
		gEngfuncs.Con_Printf( "Usage: rt_snapshot_facts <file>\n" );
		return;
	}
	RT_WriteCvars( f );
	fclose( f );
}

static void RT_Snapshot_f( void )
{
	const char *dir = "HungerRedux/snapshots";
#ifdef _WIN32
	_mkdir( dir );
#else
	mkdir( dir, 0755 );
#endif

	const char *map = RT_BenchMapName();
	time_t      now = time( NULL );
	struct tm   lt;
#ifdef _WIN32
	localtime_s( &lt, &now );
#else
	localtime_r( &now, &lt );
#endif
	char stamp[32];
	strftime( stamp, sizeof( stamp ), "%Y%m%d_%H%M%S", &lt );

	char base[256];
	Q_snprintf( base, sizeof( base ), "%s/%s_%s", dir, map[0] ? map : "nomap", stamp );

	// note: everything after the command
	char note[512] = "";
	for( int i = 1; i < gEngfuncs.Cmd_Argc(); i++ )
	{
		if( i > 1 ) Q_strncat( note, " ", sizeof( note ));
		Q_strncat( note, gEngfuncs.Cmd_Argv( i ), sizeof( note ));
	}

	char path[300];
	Q_snprintf( path, sizeof( path ), "%s.txt", base );
	FILE *f = fopen( path, "w" );
	if( !f )
	{
		gEngfuncs.Con_Printf( S_ERROR "rt_snapshot: can't write %s\n", path );
		return;
	}

	cl_entity_t *player = gEngfuncs.GetLocalPlayer();

	fprintf( f, "map %s\n", map );
	fprintf( f, "time %s\n", stamp );
	fprintf( f, "note %s\n", note );
	fprintf( f, "camera %.1f %.1f %.1f %.1f %.1f %.1f\n",
		RI.vieworg[0], RI.vieworg[1], RI.vieworg[2],
		RI.viewangles[0], RI.viewangles[1], RI.viewangles[2] );
	if( player )
		fprintf( f, "player %.1f %.1f %.1f\n", player->origin[0], player->origin[1], player->origin[2] );
	fprintf( f, "spot { \"name\": \"%s_%s\", \"map\": \"%s\", \"camera\": [%.1f, %.1f, %.1f, %.1f, %.1f, %.1f] }\n",
		map, stamp, map,
		RI.vieworg[0], RI.vieworg[1], RI.vieworg[2],
		RI.viewangles[0], RI.viewangles[1], RI.viewangles[2] );
	RT_WriteCvars( f );
	fclose( f );

	Q_snprintf( path, sizeof( path ), "%s/index.txt", dir );
	f = fopen( path, "a" );
	if( f )
	{
		fprintf( f, "%s_%s  %s  camera %.1f %.1f %.1f %.1f %.1f %.1f  %s\n",
			map, stamp, map,
			RI.vieworg[0], RI.vieworg[1], RI.vieworg[2],
			RI.viewangles[0], RI.viewangles[1], RI.viewangles[2], note );
		fclose( f );
	}

	Q_snprintf( rt_snapshot_png, sizeof( rt_snapshot_png ), "%s.png", base );
	rt_snapshot_wait = 0;

	gEngfuncs.Con_Printf( "rt_snapshot: %s_%s (screenshot once the console is closed)\n", map[0] ? map : "nomap", stamp );
}

static void RT_BenchUpscaler_f( void )
{
	gEngfuncs.Con_Printf( "upscaler: %s\n", rg_instance ? rgUtilGetUpscalerName( rg_instance ) : "" );
	gEngfuncs.Con_Printf( "frame generation: %s\n", rg_instance ? rgUtilGetFrameGenerationName( rg_instance ) : "" );
}

/*
	rt_bench_run <script>: plain text, one console command per line, plus directives
	that count only frames rendered in a fully connected world:
	  @wait <frames>     wait for N in-world frames
	  @waitmap <name>    wait until map <name> is loaded and the client is active
	  @seconds <n>       wait that long in the time of the game
	  @next <path>       wait until that file exists, delete it and go on with its lines: a window that stays open for
	                     the next version of a map, see tools/mega.py look
*/
#define RT_BENCH_MAX_LINES 1024
static struct
{
	char    *text;
	char    *lines[RT_BENCH_MAX_LINES];
	int      count;
	int      cursor;
	int      waitFrames;
	float    waitTime;
	char     waitMap[64];
	char     waitScript[MAX_SYSPATH];
	qboolean running;
} rt_bench_script;

static void RT_BenchStop( void )
{
	if( rt_bench_script.text ) free( rt_bench_script.text );
	memset( &rt_bench_script, 0, sizeof( rt_bench_script ));
}

static qboolean RT_BenchLoad( const char *path )
{
	FILE *f = fopen( path, "rb" );

	if( !f ) return false;
	RT_BenchStop();
	fseek( f, 0, SEEK_END );
	long size = ftell( f );
	fseek( f, 0, SEEK_SET );
	rt_bench_script.text = malloc( size + 1 );
	size = (long)fread( rt_bench_script.text, 1, size, f );
	rt_bench_script.text[size] = '\0';
	fclose( f );

	for( char *p = rt_bench_script.text; *p && rt_bench_script.count < RT_BENCH_MAX_LINES; )
	{
		char *line = p;
		while( *p && *p != '\n' && *p != '\r' ) p++;
		if( *p ) *p++ = '\0';
		while( *p == '\n' || *p == '\r' ) p++;
		if( *line ) rt_bench_script.lines[rt_bench_script.count++] = line;
	}
	rt_bench_script.running = true;
	gEngfuncs.Con_Printf( "rt_bench_run: %d lines\n", rt_bench_script.count );
	return true;
}

static void RT_BenchRun_f( void )
{
	if( gEngfuncs.Cmd_Argc() != 2 )
	{
		gEngfuncs.Con_Printf( "Usage: rt_bench_run <script path>\n" );
		return;
	}
	if( !RT_BenchLoad( gEngfuncs.Cmd_Argv( 1 )))
		gEngfuncs.Con_Printf( S_ERROR "rt_bench_run: can't open %s\n", gEngfuncs.Cmd_Argv( 1 ));
}

static void RT_BenchTick( void )
{
	if( !rt_bench_script.running )
		return;

	const qboolean inWorld = WORLDMODEL && ENGINE_GET_PARM( PARM_CONNSTATE ) == ca_active;

	if( inWorld && rt_bench.cameraActive )
		rt_bench.panFrame++;

	if( rt_bench_script.waitScript[0] )
	{
		char	path[MAX_SYSPATH];

		Q_strncpy( path, rt_bench_script.waitScript, sizeof( path ));
		if( RT_BenchLoad( path )) remove( path );
		return;
	}
	if( rt_bench_script.waitMap[0] )
	{
		if( !inWorld || Q_stricmp( RT_BenchMapName(), rt_bench_script.waitMap ))
			return;
		rt_bench_script.waitMap[0] = '\0';
	}
	if( rt_bench_script.waitFrames > 0 )
	{
		if( inWorld ) rt_bench_script.waitFrames--;
		return;
	}

	if( rt_bench_script.waitTime > 0.0f )
	{
		if( inWorld ) rt_bench_script.waitTime -= (float)( gpGlobals->time - gpGlobals->oldtime );
		return;
	}

	while( rt_bench_script.cursor < rt_bench_script.count )
	{
		const char *line = rt_bench_script.lines[rt_bench_script.cursor++];

		if( !Q_strncmp( line, "@wait ", 6 ))
		{
			rt_bench_script.waitFrames = Q_atoi( line + 6 );
			return;
		}
		if( !Q_strncmp( line, "@seconds ", 9 ))
		{
			rt_bench_script.waitTime = Q_atof( line + 9 );
			return;
		}
		if( !Q_strncmp( line, "@next ", 6 ))
		{
			Q_strncpy( rt_bench_script.waitScript, line + 6, sizeof( rt_bench_script.waitScript ));
			return;
		}
		if( !Q_strncmp( line, "@waitmap ", 9 ))
		{
			Q_strncpy( rt_bench_script.waitMap, line + 9, sizeof( rt_bench_script.waitMap ));
			return;
		}
		gEngfuncs.Cbuf_AddText( line );
		gEngfuncs.Cbuf_AddText( "\n" );
	}

	gEngfuncs.Con_Printf( "rt_bench_run: finished\n" );
	RT_BenchStop();
}

void RT_BenchInit( void )
{
	gEngfuncs.Cmd_AddCommand( "rt_bench_run", RT_BenchRun_f, "run a benchmark script with frame-accurate waits" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_camera", RT_BenchCamera_f, "override the render camera: x y z pitch yaw roll | off" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_pan", RT_BenchPan_f, "sweep the bench camera yaw: amplitude(deg) period(frames)" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_strafe", RT_BenchStrafe_f, "move the bench camera sideways: amplitude(units) period(frames)" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_where", RT_BenchWhere_f, "print the current view as an rt_bench_camera command" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_begin", RT_BenchBegin_f, "start collecting GPU frame timings" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_end", RT_BenchEnd_f, "append collected timings to a CSV: <path> [config]" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_capture", RT_BenchCapture_f, "write the next composed frame to a PNG" );
	gEngfuncs.Cmd_AddCommand( "rt_bench_upscaler", RT_BenchUpscaler_f, "print the active upscaler provider" );
	gEngfuncs.Cmd_AddCommand( "rt_snapshot_facts", RT_SnapshotFacts_f, "write the settings of the renderer to a file" );
	gEngfuncs.Cmd_AddCommand( "rt_snapshot", RT_Snapshot_f, "save a playtest snapshot: screenshot + map, camera, cvars (HungerRedux/snapshots) [note]" );
}
#endif

/*
===============
R_SetupRefParams

set initial params for renderer
===============
*/
void R_SetupRefParams( const ref_viewpass_t *rvp )
{
	RI.params = RP_NONE;
	RI.drawWorld = FBitSet( rvp->flags, RF_DRAW_WORLD );
	RI.onlyClientDraw = FBitSet( rvp->flags, RF_ONLY_CLIENTDRAW );
	RI.farClip = 0;

	if( !FBitSet( rvp->flags, RF_DRAW_CUBEMAP ))
		RI.drawOrtho = FBitSet( rvp->flags, RF_DRAW_OVERVIEW );
	else RI.drawOrtho = false;

	// setup viewport
	RI.viewport[0] = rvp->viewport[0];
	RI.viewport[1] = rvp->viewport[1];
	RI.viewport[2] = rvp->viewport[2];
	RI.viewport[3] = rvp->viewport[3];

	// calc FOV
	RI.fov_x = rvp->fov_x;
	RI.fov_y = rvp->fov_y;

	VectorCopy( rvp->vieworigin, RI.vieworg );
	VectorCopy( rvp->viewangles, RI.viewangles );
	VectorCopy( rvp->vieworigin, RI.pvsorigin );

#if XASH_RAYTRACING
	if( rt_bench.cameraActive && RI.drawWorld && !FBitSet( rvp->flags, RF_DRAW_CUBEMAP ))
	{
		VectorCopy( rt_bench.origin, RI.vieworg );
		VectorCopy( rt_bench.angles, RI.viewangles );
		RI.viewangles[YAW] += RT_BenchPanOffset();
		{
			vec3_t forward, right, up;
			AngleVectors( rt_bench.angles, forward, right, up );
			VectorMA( RI.vieworg, RT_BenchStrafeOffset(), right, RI.vieworg );
		}
		VectorCopy( RI.vieworg, RI.pvsorigin );
	}
#endif
}

/*
===============
R_RenderFrame
===============
*/
void R_RenderFrame( const ref_viewpass_t *rvp )
{
	if( r_norefresh->value )
		return;

	// setup the initial render params
	R_SetupRefParams( rvp );
	R_RagdollFrame();
	R_BloodPoolsDraw();

	if( gl_finish->value && RI.drawWorld )
		pglFinish();

	if( glConfig.max_multisamples > 1 && FBitSet( gl_msaa->flags, FCVAR_CHANGED ))
	{
		if( CVAR_TO_BOOL( gl_msaa ))
			pglEnable( GL_MULTISAMPLE_ARB );
		else pglDisable( GL_MULTISAMPLE_ARB );
		ClearBits( gl_msaa->flags, FCVAR_CHANGED );
	}

	// completely override rendering
	if( gEngfuncs.drawFuncs->GL_RenderFrame != NULL )
	{
		tr.fCustomRendering = true;

		if( gEngfuncs.drawFuncs->GL_RenderFrame( rvp ))
		{
			R_GatherPlayerLight();
			tr.realframecount++;
			tr.fResetVis = true;
			return;
		}
	}

	tr.fCustomRendering = false;
	if( !RI.onlyClientDraw )
		R_RunViewmodelEvents();

	tr.realframecount++; // right called after viewmodel events
	R_RenderScene();

#if XASH_RAYTRACING
    RT_TryDrawCustomChapterIntro();
#endif

	return;
}

#if XASH_RAYTRACING
enum
{
    RT_VINTAGE_OFF,
    RT_VINTAGE_CRT,
    RT_VINTAGE_200,
    RT_VINTAGE_480,
    RT_VINTAGE_720,

    RT_VINTAGE__COUNT
};
// this enum must match pVintageNames from VideoModes.cpp

static void ResolutionToRtgl( RgDrawFrameRenderResolutionParams* dst,
                              const RgExtent2D                   winsize,
                              RgExtent2D*                        storage )
{
    const float aspect = ( float )winsize.width / ( float )winsize.height;

    if( RT_CVAR_TO_INT32( rt_renderscale ) > 0 )
    {
        float scale = ( float )RT_CVAR_TO_INT32( rt_renderscale ) / 100.0f;
        scale       = RT_CLAMP( scale, 0.2f, 1.0f );

        dst->customRenderSize.width  = ( uint32_t )( scale * ( float )winsize.width );
        dst->customRenderSize.height = ( uint32_t )( scale * ( float )winsize.height );
        dst->pPixelizedRenderSize    = NULL;

        return;
    }
    else
    {
        if( RT_CVAR_TO_INT32( rt_ef_vintage ) != RT_VINTAGE_OFF )
        {
            uint32_t h_pixelized = 0;
            uint32_t h_render    = 0;

            switch( RT_CVAR_TO_INT32( rt_ef_vintage ) )
            {
                case RT_VINTAGE_200:
                    h_pixelized = 200;
                    h_render    = 400;
                    break;

                case RT_VINTAGE_480:
                    h_pixelized = 480;
                    h_render    = 600;
                    break;

                case RT_VINTAGE_CRT:
                    h_pixelized = 480;
                    h_render    = 480;
                    break;

                case RT_VINTAGE_720:
                    h_pixelized = 720;
                    h_render    = 720;
                    break;

                default:
                    gEngfuncs.Cvar_SetValue( rt_cvars.rt_ef_vintage->name, 0 );
                    dst->customRenderSize     = winsize;
                    dst->pPixelizedRenderSize = NULL;
                    return;
            }

            assert( h_render > 0 && h_pixelized > 0 );

            storage->height              = h_pixelized;
            storage->width               = ( uint32_t )( h_pixelized * aspect );
            dst->pPixelizedRenderSize    = storage;
            dst->customRenderSize.height = h_render;
            dst->customRenderSize.width  = ( uint32_t )( h_render * aspect );

            return;
        }
    }

    dst->customRenderSize     = winsize;
    dst->pPixelizedRenderSize = NULL;
}

static RgRenderSharpenTechnique GetSharpenTechniqueFromCvar()
{
    int vintage = RT_CVAR_TO_INT32( rt_ef_vintage );
    int t       = RT_CVAR_TO_INT32( rt_sharpen );

    switch( t )
    {
        case 2: return RG_RENDER_SHARPEN_TECHNIQUE_AMD_CAS;
        case 1: return RG_RENDER_SHARPEN_TECHNIQUE_NAIVE;
        default:
            // to accentuate a chunky look, because of the linear (not nearest) downscale mode
            if( vintage == RT_VINTAGE_200 || vintage == RT_VINTAGE_480 )
            {
                return RG_RENDER_SHARPEN_TECHNIQUE_AMD_CAS;
            }
            return RG_RENDER_SHARPEN_TECHNIQUE_NONE;
    }
}

static void UpscaleCvarsToRtgl( RgDrawFrameRenderResolutionParams* pDst )
{
    RgBool32 dlss_ok = rgUtilIsUpscaleTechniqueAvailable( rg_instance, RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS );
    RgBool32 fsr2_ok = rgUtilIsUpscaleTechniqueAvailable( rg_instance, RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2 );
	gEngfuncs.Cvar_Set( rt_cvars._rt_dlss_available->name, dlss_ok ? "1" : "0" );

    int nvDlss = dlss_ok ? RT_CVAR_TO_INT32( rt_upscale_dlss ) : 0;
    int amdFsr = fsr2_ok ? RT_CVAR_TO_INT32( rt_upscale_fsr2 ) : 0;

    switch( nvDlss )
    {
        case 1:
            // start with Quality
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_QUALITY;
            break;
        case 2:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_BALANCED;
            break;
        case 3:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_PERFORMANCE;
            break;
        case 4:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_ULTRA_PERFORMANCE;
            break;

        case 5:
            // use DLSS with rt_renderscale
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_NVIDIA_DLSS;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_CUSTOM;
            break;

        default: nvDlss = 0; break;
    }

    switch( amdFsr )
    {
        case 1:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_QUALITY;
            break;
        case 2:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_BALANCED;
            break;
        case 3:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_PERFORMANCE;
            break;
        case 4:
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_ULTRA_PERFORMANCE;
            break;

        case 5:
            // use FSR2 with rt_renderscale
            pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_AMD_FSR2;
            pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_CUSTOM;
            break;

        default: amdFsr = 0; break;
    }

    // both disabled
    if( nvDlss == 0 && amdFsr == 0 )
    {
        pDst->upscaleTechnique = RG_RENDER_UPSCALE_TECHNIQUE_NEAREST;
        pDst->resolutionMode   = RG_RENDER_RESOLUTION_MODE_CUSTOM;
    }

    float sharp = RT_CVAR_TO_FLOAT( rt_sharpen_intensity );
    if( sharp < 0.0f )
        sharp = 0.0f;
    if( sharp > 1.0f )
        sharp = 1.0f;
    pDst->sharpenIntensity = sharp;

    if( amdFsr || nvDlss )
    {
        pDst->sharpenTechnique =
            sharp > 0.001f ? RG_RENDER_SHARPEN_TECHNIQUE_AMD_CAS : RG_RENDER_SHARPEN_TECHNIQUE_NONE;
    }
    else
    {
        pDst->sharpenTechnique = GetSharpenTechniqueFromCvar();
    }
}

/*
==============================
They Hunger Redux screen effects

The client writes its live state into _rt_fx once per frame:
  inventory pulseAge pulseStrength breathless exhaustion danger healAge
  then four hits: age code strength, then inventoryDim heartbeat
mainui writes _rt_menu_fx (1 main menu, 2 pause menu). All tuning lives in the
rt_vhs_* / rt_fx_* cvars (Game tuning > Screen effects).
==============================
*/
#define RT_VHS_PARAMS 28
#define RT_FX_STATE 21
#define RT_VHS_LOAD( v, key ) do { \
	(v)[0] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_intensity ); \
	(v)[1] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_scanlines ); \
	(v)[2] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_lines ); \
	(v)[3] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_noise ); \
	(v)[4] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_noise_edge ); \
	(v)[5] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_noise_size ); \
	(v)[6] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_tracking ); \
	(v)[7] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_tracking_speed ); \
	(v)[8] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_tracking_height ); \
	(v)[9] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_jitter ); \
	(v)[10] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_distortion ); \
	(v)[11] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_chroma ); \
	(v)[12] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_bleed ); \
	(v)[13] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_vignette ); \
	(v)[14] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_vignette_radius ); \
	(v)[15] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_desaturate ); \
	(v)[16] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_brightness ); \
	(v)[17] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_blur ); \
	(v)[18] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_head_switch ); \
	(v)[19] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_center ); \
	(v)[20] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_center_radius ); \
	(v)[21] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_dropouts ); \
	(v)[22] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_tear ); \
	(v)[23] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_tear_speed ); \
	(v)[24] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_ringing ); \
	(v)[25] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_flagging ); \
	(v)[26] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_roll ); \
	(v)[27] = RT_CVAR_TO_FLOAT( rt_vhs_##key##_hum ); \
} while( 0 )

static void RT_VhsStore( RgPostEffectVhs *o, const float *v )
{
	o->intensity = v[0];
	o->scanlines = v[1];
	o->lineCount = v[2];
	o->noise = v[3];
	o->noiseEdge = v[4];
	o->noiseSize = v[5];
	o->tracking = v[6];
	o->trackingSpeed = v[7];
	o->trackingHeight = v[8];
	o->jitter = v[9];
	o->distortion = v[10];
	o->chroma = v[11];
	o->bleed = v[12];
	o->vignette = v[13];
	o->vignetteRadius = v[14];
	o->desaturate = v[15];
	o->brightness = v[16];
	o->blur = v[17];
	o->headSwitch = v[18];
	o->center = v[19];
	o->centerRadius = v[20];
	o->dropouts = v[21];
	o->tear = v[22];
	o->tearSpeed = v[23];
	o->ringing = v[24];
	o->flagging = v[25];
	o->roll = v[26];
	o->hum = v[27];
}

static void RT_VhsMix( float *dst, const float *a, const float *b, float t )
{
	int i;
	for( i = 0; i < RT_VHS_PARAMS; i++ )
		dst[i] = a[i] + ( b[i] - a[i] ) * t;
}

static const float *RT_FxState( void )
{
	static char last[512];
	static float state[RT_FX_STATE];
	const char *s = rt_cvars._rt_fx ? rt_cvars._rt_fx->string : "";
	if( Q_strncmp( s, last, sizeof( last )))
	{
		int i;
		const char *c = s;
		Q_strncpy( last, s, sizeof( last ));
		for( i = 0; i < RT_FX_STATE; i++ )
		{
			char *end;
			state[i] = ( i >= 7 && i < 19 && ( i - 7 ) % 3 == 0 ) ? -1.0f : 0.0f; // hit ages default to "unused"
			if( !c || !*c ) continue;
			state[i] = strtod( c, &end );
			c = ( end == c ) ? NULL : end;
		}
	}
	return state;
}

static void RT_ScreenEffects( RgPostEffectHorror *horror, RgPostEffectVhs *scene, RgPostEffectVhs *menu )
{
	const qboolean connected = ENGINE_GET_PARM( PARM_CONNSTATE ) == ca_active;
	const float *liveState = RT_FxState();
	float st[RT_FX_STATE];
	const float now = (float)gpGlobals->realtime;
	float game[RT_VHS_PARAMS], other[RT_VHS_PARAMS], mixed[RT_VHS_PARAMS];
	float pulse = 0.0f;
	int menuFx, i;

	memcpy( st, liveState, sizeof( st ));

	// Debug: force each effect on (Game tuning > Screen effects > Debug: force on)
	if( RT_CVAR_TO_BOOL( _rt_fx_force_inventory )) st[0] = 1.0f;
	if( RT_CVAR_TO_BOOL( _rt_fx_force_pulse )) { st[1] = fmodf( now, 1.5f ); st[2] = 1.0f; }
	if( RT_CVAR_TO_BOOL( _rt_fx_force_breath )) st[3] = 1.0f;
	if( RT_CVAR_TO_BOOL( _rt_fx_force_heartbeat ))
	{
		const float beatT = fmodf( now, 1.0f / 1.4f ); // ~84 bpm
		const float lub = ( beatT - 0.04f ) / 0.055f, dub = ( beatT - 0.21f ) / 0.05f;
		st[4] = 1.0f;
		st[20] = RT_CLAMP( expf( -lub * lub ) + 0.55f * expf( -dub * dub ), 0.0f, 1.0f );
	}
	if( RT_CVAR_TO_BOOL( _rt_fx_force_danger )) st[5] = 1.0f;
	if( RT_CVAR_TO_BOOL( _rt_fx_force_heal )) st[6] = fmodf( now, Q_max( RT_CVAR_TO_FLOAT( rt_fx_heal_time ), 0.1f ) + 0.6f );
	if( RT_CVAR_TO_BOOL( _rt_fx_force_blood ))
	{
		// a general hit from the left, claws from the right, a bullet from the front; every 6 s
		static const int kinds[3] = { 0, 1, 2 }, dirs[3] = { 48, 12, 0 };
		const int loop = (int)( now / 6.0f );
		for( i = 0; i < 3; i++ )
		{
			st[7 + i * 3] = fmodf( now, 6.0f ) - 0.4f * i;
			st[8 + i * 3] = (float)( kinds[i] + 4 * dirs[i] + 256 * (( loop * 3 + i ) % 250 + 1 ));
			st[9 + i * 3] = 1.0f;
		}
	}

	memset( horror, 0, sizeof( *horror ));
	memset( scene, 0, sizeof( *scene ));
	memset( menu, 0, sizeof( *menu ));

	if( connected )
	{
		// scene channel: the base look, the inventory look, a hit's pulse
		RT_VHS_LOAD( game, game );
		RT_VHS_LOAD( other, inv );
		RT_VhsMix( mixed, game, other, RT_CLAMP( st[0], 0.0f, 1.0f ));
		{
			const float len = Q_max( RT_CVAR_TO_FLOAT( rt_vhs_pulse_time ), 0.01f );
			const float age = st[1];
			if( age >= 0.0f && age < len && st[2] > 0.0f )
			{
				const float k = 1.0f - age / len;
				pulse = RT_CLAMP( st[2], 0.0f, 1.0f ) * k * k;
				RT_VHS_LOAD( other, pulse );
				other[0] = Q_max( other[0], mixed[0] );
				RT_VhsMix( mixed, mixed, other, pulse );
			}
		}
		RT_VhsStore( scene, mixed );
		scene->dim = RT_CLAMP( st[19], 0.0f, 1.0f ); // the inventory darkens the picture under the signal
		scene->isActive = scene->intensity > 0.001f || scene->dim > 0.001f;
		scene->pulse = pulse * RT_CVAR_TO_FLOAT( rt_vhs_pulse_glitch );
		scene->seed = 0.37f;

		// blood and body
		horror->isActive = true;
		for( i = 0; i < 4; i++ )
		{
			const float age = st[7 + i * 3], code = st[8 + i * 3];
			const int kind = (int)code & 3;
			const float scale = kind == 1 ? RT_CVAR_TO_FLOAT( rt_fx_blood_claw ) :
				kind == 2 ? RT_CVAR_TO_FLOAT( rt_fx_blood_bullet ) : RT_CVAR_TO_FLOAT( rt_fx_blood_general );
			horror->hitAge[i] = age;
			horror->hitCode[i] = code;
			horror->hitStrength[i] = RT_CLAMP( st[9 + i * 3] * scale * RT_CVAR_TO_FLOAT( rt_fx_blood ), 0.0f, 1.5f );
		}
		horror->bloodOpacity = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_fx_blood_opacity ), 0.0f, 1.0f );
		horror->dripSpeed = RT_CVAR_TO_FLOAT( rt_fx_blood_drip );
		horror->bloodSize = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_fx_blood_size ), 0.3f, 3.0f );
		horror->beat = RT_CLAMP( st[20], 0.0f, 1.0f );
		horror->breathless = RT_CLAMP( st[3] * RT_CVAR_TO_FLOAT( rt_fx_breath ), 0.0f, 1.0f );
		horror->exhaustion = RT_CLAMP( st[4] * RT_CVAR_TO_FLOAT( rt_fx_exhaust ), 0.0f, 1.0f );
		horror->danger = RT_CLAMP( st[5] * RT_CVAR_TO_FLOAT( rt_fx_danger ), 0.0f, 1.5f );
		horror->dangerRate = RT_CVAR_TO_FLOAT( rt_fx_danger_rate );
		{
			const float len = Q_max( RT_CVAR_TO_FLOAT( rt_fx_heal_time ), 0.1f );
			const float age = st[6];
			if( age > 0.0f && age < len )
			{
				const float up = RT_CLAMP( age / 0.12f, 0.0f, 1.0f );
				const float down = 1.0f - RT_CLAMP(( age - len * 0.3f ) / ( len * 0.7f ), 0.0f, 1.0f );
				horror->heal = up * down * down * RT_CVAR_TO_FLOAT( rt_fx_heal );
				horror->healAge = age;
			}
		}
	}

	// menu channel, over the blurred picture and under the menu windows
	menuFx = RT_CVAR_TO_INT32( _rt_menu_fx );
	if( RT_CVAR_TO_BOOL( _rt_fx_force_pause )) menuFx = 2;
	if( RT_CVAR_TO_BOOL( _rt_fx_force_main )) menuFx = 1;
	if( menuFx == 1 || menuFx == 2 )
	{
		if( menuFx == 1 ) RT_VHS_LOAD( mixed, main );
		else RT_VHS_LOAD( mixed, pause );
		RT_VhsStore( menu, mixed );
		menu->isActive = menu->intensity > 0.001f;
		menu->seed = menuFx == 1 ? 0.71f : 0.13f;
	}
}

#endif

/*
===============
R_EndFrame
===============
*/
void R_EndFrame( void )
{
	// flush any remaining 2D bits
	R_Set2DMode( false );
	gEngfuncs.GL_SwapBuffers();

#if XASH_RAYTRACING
    RT_OnBeforeDrawFrame();
    RT_UploadAllLights();
    R_FireSubmit();

    RgExtent2D       pixstorage = { 0 };
    const RgExtent2D winsize    = { .width = gpGlobals->width, .height = gpGlobals->height };

    RgDrawFrameRenderResolutionParams resolution_params = {
        .sType = RG_STRUCTURE_TYPE_RENDER_RESOLUTION,
        .pNext = NULL,
    };
    ResolutionToRtgl( &resolution_params, winsize, &pixstorage );
    UpscaleCvarsToRtgl( &resolution_params );

    {
        static float prevvalue = 0;

        if( fabsf( RT_CVAR_TO_FLOAT( rt_classic ) - prevvalue ) > 0.9f )
        {
            resolution_params.resetUpscalerHistory = true;
        }
        prevvalue = RT_CVAR_TO_FLOAT( rt_classic );
    }

	float lightstyles[ RT_ARRAYSIZE( tr.lightstylevalue ) ];
    for( uint32_t i = 0; i < RT_ARRAYSIZE( tr.lightstylevalue ); i++ )
    {
        lightstyles[ i ] = ( float )bound( 0, tr.lightstylevalue[ i ], 255 ) / 255.0f;
    }

    // characters the grass parts around: the local player and live monsters drawn this
    // frame, nearest the camera first
    float    grassActors[ 8 ][ 4 ] = { { 0 } };
    uint32_t grassActorCount       = 0;
    {
        float best[ 8 ] = { 0 };
        const cl_entity_t* local = gEngfuncs.GetLocalPlayer();
        const cl_entity_t* list[ MAX_VISIBLE_PACKET + 1 ];
        int                n = 0;
        if( local )
            list[ n++ ] = local;
        for( int e = 0; e < tr.draw_list->num_solid_entities && n < MAX_VISIBLE_PACKET + 1; e++ )
        {
            const cl_entity_t* ent = tr.draw_list->solid_entities[ e ];
            if( ent && ent != local && ent->model && ent->model->type == mod_studio &&
                ( ent->curstate.movetype == MOVETYPE_STEP || ent->player ) )
                list[ n++ ] = ent;
        }
        for( int e = 0; e < n; e++ )
        {
            const cl_entity_t* ent = list[ e ];
            vec3_t feet;
            VectorCopy( ent->origin, feet );
            // players are centred in their hull, monsters stand on their origin
            if( ent == local || ent->player )
                feet[ 2 ] += ent->curstate.mins[ 2 ] < -1.0f ? ent->curstate.mins[ 2 ] : -36.0f;
            const float dx = feet[ 0 ] - RI.vieworg[ 0 ], dy = feet[ 1 ] - RI.vieworg[ 1 ], dz = feet[ 2 ] - RI.vieworg[ 2 ];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if( d2 > 1500.0f * 1500.0f )
                continue;
            uint32_t slot = grassActorCount;
            if( grassActorCount == 8 )
            {
                slot = 0;
                for( int k = 1; k < 8; k++ )
                    if( best[ k ] > best[ slot ] )
                        slot = k;
                if( best[ slot ] <= d2 )
                    continue;
            }
            else
                grassActorCount++;
            best[ slot ] = d2;
            const float w = ent->curstate.maxs[ 0 ] - ent->curstate.mins[ 0 ];
            grassActors[ slot ][ 0 ] = feet[ 0 ];
            grassActors[ slot ][ 1 ] = feet[ 1 ];
            grassActors[ slot ][ 2 ] = feet[ 2 ];
            grassActors[ slot ][ 3 ] = w > 8.0f && w < 200.0f ? w * 0.55f : 18.0f;
        }
    }

    RgDrawFrameIlluminationParams illum_params = {
        .sType                              = RG_STRUCTURE_TYPE_ILLUMINATION,
        .pNext                              = &resolution_params,
        .maxBounceShadows                   = RT_CVAR_TO_UINT32( rt_shadowrays ),
        .enableSecondBounceForIndirect      = RT_CVAR_TO_BOOL( rt_indir2bounces ),
        .cellWorldSize                      = METRIC_TO_QUAKEUNIT( 2.0f ),
        .directDiffuseSensitivityToChange   = 1.0f,
        .indirectDiffuseSensitivityToChange = 0.75f,
        .specularSensitivityToChange        = 1.0f,
        .polygonalLightSpotlightFactor      = RT_CVAR_TO_FLOAT( rt_light_poly_spot ),
        .lightUniqueIdIgnoreFirstPersonViewerShadows =
            rt_state.flashlight_uniqueid ? &rt_state.flashlight_uniqueid : NULL,
        .lightstyleValuesCount = RT_ARRAYSIZE( lightstyles ),
        .pLightstyleValues     = lightstyles,
        .radianceCache         = RT_CVAR_TO_BOOL( rt_sharc ),
        .directDiffuseMult     = RT_CVAR_TO_FLOAT( rt_light_direct_mult ),
        .indirectDiffuseMult   = RT_CVAR_TO_FLOAT( rt_light_indirect_mult ),
        .debugShowFlags        = RT_CVAR_TO_UINT32( rt_debug_show ),
        .aoStrength            = RT_CVAR_TO_FLOAT( rt_ao ),
        .aoRadius              = RT_CVAR_TO_FLOAT( rt_ao_radius ),
        .hybridEnable            = RT_CVAR_TO_BOOL( rt_hybrid ),
        .hybridMaxShadowedLights = RT_CVAR_TO_UINT32( rt_hybrid_lights ),
        .hybridUnshadowedFill    = RT_CVAR_TO_FLOAT( rt_hybrid_fill ),
        .hybridIndirectSource    = RT_CVAR_TO_UINT32( rt_hybrid_indirect ),
        .hybridAmbientColor      = { 0.02f, 0.02f, 0.02f },
        .hybridLightmapScale     = RT_CVAR_TO_FLOAT( rt_hybrid_lm_scale ),
        .hybridAoRays            = RT_CVAR_TO_UINT32( rt_hybrid_ao_rays ),
        .hybridSpecularAmbient   = RT_CVAR_TO_FLOAT( rt_hybrid_spec_ambient ),
        .hybridShadowSamples     = RT_CVAR_TO_UINT32( rt_hybrid_shadow_samples ),
        .hybridLightSize         = RT_CVAR_TO_FLOAT( rt_hybrid_light_size ),
        .grassWindStrength       = RT_CVAR_TO_FLOAT( rt_grass_wind ),
        .grassWindSpeed          = RT_CVAR_TO_FLOAT( rt_grass_wind_speed ),
        .grassWindDirection      = RT_CVAR_TO_FLOAT( rt_grass_wind_dir ),
        .grassWindGust           = RT_CVAR_TO_FLOAT( rt_grass_wind_gust ),
        .grassTranslucency       = RT_CVAR_TO_FLOAT( rt_grass_translucency ),
        .grassActorCount         = grassActorCount,
        .grassPush               = RT_CVAR_TO_FLOAT( rt_grass_push ),
        .treeSway                = RT_CVAR_TO_FLOAT( rt_tree_sway ),
        .treeShadowOpacity       = RT_CVAR_TO_FLOAT( rt_tree_shadow_opacity ),
        .treeShadowSoftness      = RT_CVAR_TO_FLOAT( rt_tree_shadow_soft ),
        .groundBlendWidth        = RT_CVAR_TO_FLOAT( rt_ground_blend ),
        .groundDitherCell        = RT_CVAR_TO_FLOAT( rt_ground_dither ),
        .hybridTemporalFrames    = RT_CVAR_TO_UINT32( rt_hybrid_temporal ),
        .hybridLightMinShare     = RT_CVAR_TO_FLOAT( rt_hybrid_light_share ),
        .hybridQuarterRays       = RT_CVAR_TO_UINT32( rt_hybrid_quarter_rays ),
        .hybridBakedShadows      = RT_CVAR_TO_BOOL( rt_hybrid_baked_shadows ),
        .lightmapBake            = RT_CVAR_TO_BOOL( rt_lightmap_bake ),
        .lightmapBakeSamples     = RT_CVAR_TO_UINT32( rt_lightmap_samples ),
    };
    memcpy( illum_params.grassActors, grassActors, sizeof( grassActors ) );
    // moving brush entities drawn this frame (func_rotating...): the renderer moves the
    // vegetation it grew on them along
    for( uint32_t li = 0; li < 2; li++ )
    {
        const uint32_t      cnt  = li == 0 ? tr.draw_list->num_solid_entities : tr.draw_list->num_trans_entities;
        cl_entity_t* const* list = li == 0 ? tr.draw_list->solid_entities : tr.draw_list->trans_entities;
        for( uint32_t e = 0; e < cnt && illum_params.moverCount < 16; e++ )
        {
            const cl_entity_t* ent = list[ e ];
            if( !ent || !ent->model || ent->model->type != mod_brush || ent->model->name[ 0 ] != '*' )
                continue;
            if( VectorIsNull( ent->angles ) )
                continue;
            matrix4x4 m;
            Matrix4x4_CreateFromEntity( m, ent->angles, ent->origin, 1.0f );
            const uint32_t k = illum_params.moverCount++;
            illum_params.moverModel[ k ] = ( uint32_t )Q_atoi( ent->model->name + 1 );
            for( int r = 0; r < 3; r++ )
                for( int c = 0; c < 4; c++ )
                    illum_params.moverTransform[ k ][ r ][ c ] = m[ r ][ c ];
        }
    }
    if( RT_CVAR_TO_STR( rt_hybrid_ambient ) )
    sscanf( RT_CVAR_TO_STR( rt_hybrid_ambient ), "%f %f %f",
            &illum_params.hybridAmbientColor.data[ 0 ],
            &illum_params.hybridAmbientColor.data[ 1 ],
            &illum_params.hybridAmbientColor.data[ 2 ] );

    RgFloat3D look_wb = { 0, 0, 0 }, look_sh = { 0, 0, 0 }, look_hi = { 0, 0, 0 }, look_hal = { 1, 1, 1 };
    sscanf( RT_CVAR_TO_STR( rt_look_wb ), "%f %f %f", &look_wb.data[ 0 ], &look_wb.data[ 1 ], &look_wb.data[ 2 ] );
    sscanf( RT_CVAR_TO_STR( rt_look_shadows ), "%f %f %f", &look_sh.data[ 0 ], &look_sh.data[ 1 ], &look_sh.data[ 2 ] );
    sscanf( RT_CVAR_TO_STR( rt_look_highlights ), "%f %f %f", &look_hi.data[ 0 ], &look_hi.data[ 1 ], &look_hi.data[ 2 ] );
    sscanf( RT_CVAR_TO_STR( rt_look_halation ), "%f %f %f", &look_hal.data[ 0 ], &look_hal.data[ 1 ], &look_hal.data[ 2 ] );

    RgDrawFrameTonemappingParams tnmp_params = {
        .sType                = RG_STRUCTURE_TYPE_TONEMAPPING,
        .pNext                = &illum_params,
        .disableEyeAdaptation = false,
        .ev100Min             = RT_CVAR_TO_FLOAT( rt_tnmp_ev100_min ),
        .ev100Max             = RT_CVAR_TO_FLOAT( rt_tnmp_ev100_max ),
        .luminanceWhitePoint  = RT_CVAR_TO_FLOAT( rt_classic_white ),
        .saturation           = { RT_CVAR_TO_FLOAT( rt_tnmp_saturation_r ),
                                  RT_CVAR_TO_FLOAT( rt_tnmp_saturation_g ),
                                  RT_CVAR_TO_FLOAT( rt_tnmp_saturation_b ) },
        .crosstalk            = { RT_CVAR_TO_FLOAT( rt_tnmp_crosstalk_r ),
                                  RT_CVAR_TO_FLOAT( rt_tnmp_crosstalk_g ),
                                  RT_CVAR_TO_FLOAT( rt_tnmp_crosstalk_b ) },
        .look = {
            .enable        = RT_CVAR_TO_BOOL( rt_look ),
            .tonemapper    = RT_CVAR_TO_UINT32( rt_look_tonemapper ),
            .contrast      = RT_CVAR_TO_FLOAT( rt_look_contrast ),
            .hdrMax        = RT_CVAR_TO_FLOAT( rt_look_hdrmax ),
            .midGreyOut    = RT_CVAR_TO_FLOAT( rt_look_midgrey ),
            .inset         = RT_CVAR_TO_FLOAT( rt_look_inset ),
            .outset        = RT_CVAR_TO_FLOAT( rt_look_outset ),
            .saturation    = RT_CVAR_TO_FLOAT( rt_look_saturation ),
            .whiteBalance  = look_wb,
            .shadowTint    = look_sh,
            .highlightTint = look_hi,
            .blackLift     = RT_CVAR_TO_FLOAT( rt_look_lift ),
            .whiteClip     = RT_CVAR_TO_FLOAT( rt_look_clip ),
            .fade          = RT_CVAR_TO_FLOAT( rt_look_fade ),
            .vignette      = RT_CVAR_TO_FLOAT( rt_look_vignette ),
            .posterize     = RT_CVAR_TO_FLOAT( rt_look_posterize ),
            .dither        = RT_CVAR_TO_FLOAT( rt_look_dither ),
            .grain         = RT_CVAR_TO_FLOAT( rt_look_grain ),
            .grainSize     = RT_CVAR_TO_FLOAT( rt_look_grain_size ),
            .grainShadows  = RT_CVAR_TO_FLOAT( rt_look_grain_shadows ),
            .weave         = RT_CVAR_TO_FLOAT( rt_look_weave ),
            .flicker       = RT_CVAR_TO_FLOAT( rt_look_flicker ),
            .bloomTint     = look_hal,
        },
    };

    RgDrawFrameBloomParams bloom_params = {
        .sType          = RG_STRUCTURE_TYPE_BLOOM,
        .pNext          = &tnmp_params,
        .bloomIntensity = RT_CVAR_TO_BOOL( rt_bloom ) && RT_CVAR_TO_FLOAT( rt_classic ) < 0.5f
                              ? RT_CVAR_TO_FLOAT( rt_bloom_intensity )
                              : 0.0f,
        .inputThreshold = RT_CVAR_TO_FLOAT( rt_bloom_threshold ),
        .bloomEmissionMultiplier = RT_CVAR_TO_FLOAT( rt_bloom_emis_mult ),
        .lensDirtIntensity =
            RT_CVAR_TO_BOOL( rt_bloom_dirt_enable ) ? RT_CVAR_TO_FLOAT( rt_bloom_dirt ) : 0.0f,
        .lightShaftsIntensity = RT_CVAR_TO_FLOAT( rt_classic ) < 0.5f ? RT_CVAR_TO_FLOAT( rt_shafts ) : 0.0f,
        .lightShaftsLength    = RT_CVAR_TO_FLOAT( rt_shafts_length ),
        .skyClouds            = RT_CVAR_TO_FLOAT( rt_sky_clouds ),
        .skyCloudSpeed        = RT_CVAR_TO_FLOAT( rt_sky_cloud_speed ),
        .skyStars             = RT_CVAR_TO_FLOAT( rt_sky_stars ),
        .skyGlow              = RT_CVAR_TO_FLOAT( rt_sky_glow ),
        .bloomSunIntensity    = RT_CVAR_TO_BOOL( rt_bloom ) && RT_CVAR_TO_FLOAT( rt_classic ) < 0.5f
                                    ? RT_CVAR_TO_FLOAT( rt_bloom_sun_intensity )
                                    : 0.0f,
        .bloomSunThreshold    = RT_CVAR_TO_FLOAT( rt_bloom_sun_threshold ),
        .bloomVolumetricMult  = RT_CVAR_TO_FLOAT( rt_bloom_volumetric ),
        .bloomLampIntensity   = RT_CVAR_TO_BOOL( rt_bloom ) && RT_CVAR_TO_FLOAT( rt_classic ) < 0.5f
                                    ? RT_CVAR_TO_FLOAT( rt_bloom_lamp_intensity )
                                    : 0.0f,
        .bloomLampThreshold   = RT_CVAR_TO_FLOAT( rt_bloom_lamp_threshold ),
    };

    RgMediaType cameramedia =
        ENGINE_GET_PARM( PARM_WATER_LEVEL ) > 2 ? RG_MEDIA_TYPE_WATER : RG_MEDIA_TYPE_VACUUM;

    RgDrawFrameReflectRefractParams refl_refr_params = {
        .sType                   = RG_STRUCTURE_TYPE_REFLECTREFRACT,
        .pNext                   = &bloom_params,
        .maxReflectRefractDepth  = RT_CVAR_TO_UINT32( rt_reflrefr_depth ),
        .typeOfMediaAroundCamera = cameramedia,
        .indexOfRefractionGlass  = RT_CVAR_TO_FLOAT( rt_refr_glass ),
        .indexOfRefractionWater  = RT_CVAR_TO_FLOAT( rt_refr_water ),
        .thinMediaWidth          = METRIC_TO_QUAKEUNIT( RT_CVAR_TO_FLOAT( rt_refr_thinwidth ) ),
        .waterWaveSpeed          = METRIC_TO_QUAKEUNIT( 0.4f ),
        .waterWaveNormalStrength = RT_CVAR_TO_FLOAT( rt_normalmap_stren_water ),
        .waterColor              = { RT_CVAR_TO_FLOAT( rt_me_water_r ) / 255.0f,
                                     RT_CVAR_TO_FLOAT( rt_me_water_g ) / 255.0f,
                                     RT_CVAR_TO_FLOAT( rt_me_water_b ) / 255.0f },
        .acidColor               = { 0.1f, 1.0f, 0.01f },
        .acidDensity             = 100,
        .waterWaveTextureDerivativesMultiplier = 5,
        .waterTextureAreaScale                 = METRIC_TO_QUAKEUNIT( 1.0f ),
        .portalNormalTwirl                     = 0,
        .waterRefractionDistortion             = Q_max( RT_CVAR_TO_FLOAT( rt_water_refr_distort ), 0.001f ),
        .waterRefractionBend                   = Q_max( RT_CVAR_TO_FLOAT( rt_water_refr_bend ), 0.0f ),
    };

    #define VectorPow( v, a ) \
        ( ( v )[ 0 ] = powf( ( v )[ 0 ], ( a ) ), \
          ( v )[ 1 ] = powf( ( v )[ 1 ], ( a ) ), \
          ( v )[ 2 ] = powf( ( v )[ 2 ], ( a ) ) )

    // because 1 quake unit is not 1 meter
    VectorPow( refl_refr_params.waterColor.data, QUAKEUNIT_IN_METERS );

    // a map without a single sky surface (caves, sealed interiors) gets no sky light: any
    // that reached it would come only through cracks between the scene's meshes
    static const model_t* skyCheckedWorld = NULL;
    static qboolean       worldHasSky     = true;
    if( WORLDMODEL != skyCheckedWorld )
    {
        skyCheckedWorld = WORLDMODEL;
        worldHasSky     = !WORLDMODEL;
        if( WORLDMODEL )
        {
            for( int s = 0; s < WORLDMODEL->numsurfaces; s++ )
            {
                if( WORLDMODEL->surfaces[ s ].flags & SURF_DRAWSKY )
                {
                    worldHasSky = true;
                    break;
                }
            }
            if( RT_IsOpenWorld() )
            {
                worldHasSky = true;
            }
            if( !worldHasSky )
            {
                gEngfuncs.Con_Printf( "%s has no sky surfaces: sky light off\n", WORLDMODEL->name );
            }
        }
    }

    RgDrawFrameSkyParams sky_params = {
        .sType              = RG_STRUCTURE_TYPE_SKY,
        .pNext              = &refl_refr_params,
        .skyType            = RI.isSkyVisible ? RG_SKY_TYPE_RASTERIZED_GEOMETRY : RG_SKY_TYPE_COLOR,
        .skyColorDefault    = { 0, 0, 0 },
        .skyColorMultiplier = worldHasSky ? RT_CVAR_TO_FLOAT( rt_sky ) : 0.0f,
        .skyColorSaturation = RT_CVAR_TO_FLOAT( rt_sky_saturation ),
        .skyViewerPosition  = RT_VEC3( RI.vieworg ),
        .pSkyName           = MOVEVARS ? MOVEVARS->skyName : NULL,
        .proceduralSky      = RT_CVAR_TO_BOOL( rt_sky_procedural ),
    };
    // the storm: where rain stops, and the map's name for a sky picked for this map alone
    static char weatherMapName[ 64 ];
    if( WORLDMODEL )
    {
        const char* n = WORLDMODEL->name;
        if( Q_strncmp( n, "maps/", 5 ) == 0 )
        {
            n += 5;
        }
        Q_strncpy( weatherMapName, n, sizeof( weatherMapName ) );
        char* e = Q_strstr( weatherMapName, ".bsp" );
        if( e )
        {
            *e = '\0';
        }
        sky_params.pMapName = weatherMapName;
    }
    R_WeatherFillSky( &sky_params );
	
    RgDrawFrameVolumetricParams volumetric_params = {
        .sType  = RG_STRUCTURE_TYPE_VOLUMETRIC,
        .pNext  = &sky_params,
        .enable = RT_CVAR_TO_UINT32( rt_volume_type ) != 0 && RT_CVAR_TO_FLOAT( rt_classic ) < 0.5f,
        .maxHistoryLength =
            RT_CVAR_TO_UINT32( rt_volume_type ) == 1 ? RT_CVAR_TO_FLOAT( rt_volume_history ) : 0,
        .useSimpleDepthBased     = RT_CVAR_TO_UINT32( rt_volume_type ) == 2,
        .volumetricFar           = RT_CVAR_TO_FLOAT( rt_volume_far ),
        .ambientColor            = { RT_CVAR_TO_FLOAT( rt_volume_ambient ),
                                     RT_CVAR_TO_FLOAT( rt_volume_ambient ),
                                     RT_CVAR_TO_FLOAT( rt_volume_ambient ) },
        .scaterring              = RT_CVAR_TO_FLOAT( rt_volume_scatter ),
        .assymetry               = RT_CVAR_TO_FLOAT( rt_volume_lassymetry ),
        .useIlluminationVolume   = RT_CVAR_TO_BOOL( rt_volume_illumgrid ),
        .fallbackSourceColor     = { 0, 0, 0 },
        .fallbackSourceDirection = { 0, -1, 0 },
        .lightMultiplier         = RT_CVAR_TO_FLOAT( rt_volume_lintensity ),
        .lightSamples            = RT_CVAR_TO_UINT32( rt_volume_lights ),
        .noiseAmount             = RT_CVAR_TO_FLOAT( rt_volume_noise ),
        .noiseScale              = RT_CVAR_TO_FLOAT( rt_volume_noise_scale ),
        .noiseSpeed              = RT_CVAR_TO_FLOAT( rt_volume_noise_speed ),
        .sunShaftMultiplier      = RT_CVAR_TO_FLOAT( rt_volume_sun ),
    };

    RgDrawFrameTexturesParams texture_params = {
        .sType                  = RG_STRUCTURE_TYPE_TEXTURES,
        .pNext                  = &volumetric_params,
        // retro texels are sharpened in the shader, which needs linear filtering
        .dynamicSamplerFilter   = RT_CVAR_TO_BOOL( rt_texture_nearest ) && !RT_CVAR_TO_BOOL( rt_retro )
                                      ? RG_SAMPLER_FILTER_NEAREST
                                      : RG_SAMPLER_FILTER_LINEAR,
        .normalMapStrength      = RT_CVAR_TO_FLOAT( rt_normalmap_stren ),
        .emissionMapBoost       = RT_CVAR_TO_FLOAT( rt_emis_mapboost ),
        .emissionMaxScreenColor = RT_CVAR_TO_FLOAT( rt_emis_maxscrcolor ),
        .retroFlags             = RT_CVAR_TO_BOOL( rt_retro )
                                      ? ( RG_RETRO_TEXELS | RG_RETRO_ALBEDO_ONLY |
                                          ( RT_CVAR_TO_BOOL( rt_retro_texel_light ) ? RG_RETRO_TEXEL_LIGHTING : 0 ) )
                                      : 0,
        .retroRoughness         = RT_CVAR_TO_FLOAT( rt_retro_roughness ),
        .retroTexelNormalStrength = RT_CVAR_TO_FLOAT( rt_retro_texel_normal ),
        .retroTexelShade          = RT_CVAR_TO_FLOAT( rt_retro_texel_shade ),
    };

    RgDrawFrameLightmapParams lightmap_params = {
        .sType                  = RG_STRUCTURE_TYPE_LIGHTMAP,
        .pNext                  = &texture_params,
        .lightmapScreenCoverage = RT_CVAR_TO_FLOAT( rt_classic ),
    };

	qboolean skipframe = false;
    if( rt_cvars._rt_skipframe )
    {
        skipframe = RT_CVAR_TO_BOOL( _rt_skipframe );
        gEngfuncs.Cvar_Set( rt_cvars._rt_skipframe->name, "0" );
    }

    RgPostEffectCRT crt_effect = {
        .isActive =
            RT_CVAR_TO_BOOL( rt_ef_crt ) || RT_CVAR_TO_INT32( rt_ef_vintage ) == RT_VINTAGE_CRT,
    };

	const float chromatic_aberration_intensity = Q_max(
		RT_CVAR_TO_FLOAT( rt_ef_chraber ), RT_CVAR_TO_FLOAT( _rt_stealth_chraber ) );
    RgPostEffectChromaticAberration chromatic_aberration_effect = {
		.isActive              = chromatic_aberration_intensity > 0.0f,
		.transitionDurationIn  = 0,
		.transitionDurationOut = 0,
		.intensity             = chromatic_aberration_intensity,
    };

	RgPostEffectRadialBlur menu_blur_effect = {
		.isActive = RT_CVAR_TO_BOOL( _rt_menu_blur ),
		.transitionDurationIn = 0.18f,
		.transitionDurationOut = 0.18f,
	};

	RgPostEffectInverseBlackAndWhite vision_selective_effect = {
		.isActive = RT_CVAR_TO_BOOL( _rt_vision_selective ),
		.transitionDurationIn = 0.35f,
		.transitionDurationOut = 0.5f,
		.preserveRed = true,
	};

    RgPostEffectWaves waves_effect = {
        .isActive              = cameramedia != RG_MEDIA_TYPE_VACUUM,
        .transitionDurationIn  = 0.1f,
        .transitionDurationOut = 0.75f,
        .amplitude             = RT_CVAR_TO_FLOAT( rt_ef_water ) * 0.01f,
        .speed                 = 1.0f,
        .xMultiplier           = 0.5f,
    };

	if( rt_state.killfx_triggered )
	{
		rt_state.killfx_triggered = false;
		rt_state.killfx_end_time = gpGlobals->realtime +
			RT_CLAMP( RT_CVAR_TO_FLOAT( rt_killfx_distortion_duration ), 0.0f, 5.0f );
	}

	RgPostEffectColorTint killfx_lens = {
		.isActive = RT_CVAR_TO_BOOL( rt_killfx_distortion ) &&
			gpGlobals->realtime < rt_state.killfx_end_time,
		.transitionDurationIn = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_killfx_distortion_fade_in ), 0.0f, 5.0f ),
		.transitionDurationOut = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_killfx_distortion_fade_out ), 0.0f, 5.0f ),
		.intensity = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_killfx_lens_strength ), 0.0f, 0.5f ),
		// A negative red component selects the private radial-lens shader mode.
		.color = { -1.0f, 0.0f, 0.0f },
	};
	
	RgPostEffectTeleport teleport_effect = {
        .isActive              = true,
        .transitionDurationIn  = 1.5f,
        .transitionDurationOut = 0.1f,
    };

	RgDrawFrameDenoiserParams denoiser_params = {
		.sType    = RG_STRUCTURE_TYPE_DENOISER,
		.pNext    = &lightmap_params,
		.denoiser = RT_CVAR_TO_INT32( rt_denoiser ) == 1 ? RG_DENOISER_NRD_RELAX : RG_DENOISER_SVGF,
	};

	RgDrawFrameFrameGenerationParams framegen_params = {
		.sType          = RG_STRUCTURE_TYPE_FRAME_GENERATION,
		.pNext          = &denoiser_params,
		.enable         = RT_CVAR_TO_BOOL( rt_framegen ),
		// loading screens and disconnected menus are not interpolated
		.skipGeneration = ENGINE_GET_PARM( PARM_CONNSTATE ) != ca_active,
	};

	RgDrawFrameInteractionOutlineParams interaction_outline_params = {
		.sType = RG_STRUCTURE_TYPE_INTERACTION_OUTLINE,
		.pNext = &framegen_params,
		.coreColor = {
			RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_core_r ) / 255.0f, 0.0f, 1.0f ),
			RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_core_g ) / 255.0f, 0.0f, 1.0f ),
			RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_core_b ) / 255.0f, 0.0f, 1.0f ),
		},
		.nearbyCoreWidth = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_core_width ), 0.1f, 16.0f ),
		.selectedCoreWidth = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_selected_core_width ), 0.1f, 16.0f ),
		.coreIntensity = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_core_intensity ), 0.0f, 8.0f ),
		.haloFalloff = RT_CLAMP( RT_CVAR_TO_FLOAT( rt_interact_outline_halo_falloff ), 0.1f, 16.0f ),
		.diagnosticView = (RgInteractionOutlineDiagnosticView)bound( 0,
			RT_CVAR_TO_INT32( rt_interact_outline_diagnostic_view ), 5 ),
	};

	RgPostEffectHorror horror_effect;
	RgPostEffectVhs vhs_scene_effect, vhs_menu_effect;
	RT_ScreenEffects( &horror_effect, &vhs_scene_effect, &vhs_menu_effect );

	RgDrawFramePostEffectsParams posteffect_params = {
		.sType                = RG_STRUCTURE_TYPE_POSTEFFECTS,
		.pNext                = &interaction_outline_params,
        .pChromaticAberration = &chromatic_aberration_effect,
		.pInverseBlackAndWhite = &vision_selective_effect,
		.pRadialBlur           = &menu_blur_effect,
		.pColorTint            = &killfx_lens,
        .pTeleport            = RT_IsPortalPosteffectActive() ? &teleport_effect : NULL,
        .pWaves = ENGINE_GET_PARM( PARM_CONNSTATE ) == ca_active ? &waves_effect : NULL,
        .pCRT   = &crt_effect,
		.pHorror   = &horror_effect,
		.pVhsScene = &vhs_scene_effect,
		.pVhsMenu  = &vhs_menu_effect,
    };

    RgDrawFrameInfo info = {
        .fovYRadians      = DEG2RAD( RI.fov_y ),
        .cameraNear       = R_GetNearClip(),
        .cameraFar        = R_GetFarClip(),
        .rayLength        = R_GetFarClip(),
        .rayCullMaskWorld = RG_DRAW_FRAME_RAY_CULL_WORLD_0_BIT |
                            RG_DRAW_FRAME_RAY_CULL_WORLD_1_BIT | RG_DRAW_FRAME_RAY_CULL_SKY_BIT,
        .presentPrevFrame = skipframe,
        .currentTime      = gpGlobals->realtime,
        .vsync            = RT_CVAR_TO_BOOL( rt_vsync ),
        .pParams          = &posteffect_params,
    };

    // reinterpret cast to make matrices column-major
    matrix4x4* v = ( matrix4x4* )&info.view;
    Matrix4x4_Transpose( *v, RI.worldviewMatrix );

    PROF_BEGIN( submitStart );
    RT_SnapshotFrame();
    R_BudgetFrame();
    RgResult r = rgDrawFrame( rg_instance, &info );
    RG_CHECK( r );
    R_WeatherAfterFrame( rg_instance, RI.vieworg );
    PROF_END( PROF_SUBMIT, submitStart );

    RT_BenchTick();
#endif
    if( r_prof_on )
        R_ProfAdd( PROF_RENDER, R_ProfNow() - r_prof_frameStart );
    R_ProfFrame();
}

/*
===============
R_DrawCubemapView
===============
*/
void R_DrawCubemapView( const vec3_t origin, const vec3_t angles, int size )
{
	ref_viewpass_t rvp;

	// basic params
	rvp.flags = rvp.viewentity = 0;
	SetBits( rvp.flags, RF_DRAW_WORLD );
	SetBits( rvp.flags, RF_DRAW_CUBEMAP );

	rvp.viewport[0] = rvp.viewport[1] = 0;
	rvp.viewport[2] = rvp.viewport[3] = size;
	rvp.fov_x = rvp.fov_y = 90.0f; // this is a final fov value

	// setup origin & angles
	VectorCopy( origin, rvp.vieworigin );
	VectorCopy( angles, rvp.viewangles );

	R_RenderFrame( &rvp );

	RI.viewleaf = NULL;		// force markleafs next frame
}

/*
===============
CL_FxBlend
===============
*/
int CL_FxBlend( cl_entity_t *e )
{
	int	blend = 0;
	float	offset, dist;
	vec3_t	tmp;

	offset = ((int)e->index ) * 363.0f; // Use ent index to de-sync these fx

	switch( e->curstate.renderfx )
	{
	case kRenderFxPulseSlowWide:
		blend = e->curstate.renderamt + 0x40 * sin( gpGlobals->time * 2 + offset );
		break;
	case kRenderFxPulseFastWide:
		blend = e->curstate.renderamt + 0x40 * sin( gpGlobals->time * 8 + offset );
		break;
	case kRenderFxPulseSlow:
		blend = e->curstate.renderamt + 0x10 * sin( gpGlobals->time * 2 + offset );
		break;
	case kRenderFxPulseFast:
		blend = e->curstate.renderamt + 0x10 * sin( gpGlobals->time * 8 + offset );
		break;
	case kRenderFxFadeSlow:
		if( RP_NORMALPASS( ))
		{
			if( e->curstate.renderamt > 0 )
				e->curstate.renderamt -= 1;
			else e->curstate.renderamt = 0;
		}
		blend = e->curstate.renderamt;
		break;
	case kRenderFxFadeFast:
		if( RP_NORMALPASS( ))
		{
			if( e->curstate.renderamt > 3 )
				e->curstate.renderamt -= 4;
			else e->curstate.renderamt = 0;
		}
		blend = e->curstate.renderamt;
		break;
	case kRenderFxSolidSlow:
		if( RP_NORMALPASS( ))
		{
			if( e->curstate.renderamt < 255 )
				e->curstate.renderamt += 1;
			else e->curstate.renderamt = 255;
		}
		blend = e->curstate.renderamt;
		break;
	case kRenderFxSolidFast:
		if( RP_NORMALPASS( ))
		{
			if( e->curstate.renderamt < 252 )
				e->curstate.renderamt += 4;
			else e->curstate.renderamt = 255;
		}
		blend = e->curstate.renderamt;
		break;
	case kRenderFxStrobeSlow:
		blend = 20 * sin( gpGlobals->time * 4 + offset );
		if( blend < 0 ) blend = 0;
		else blend = e->curstate.renderamt;
		break;
	case kRenderFxStrobeFast:
		blend = 20 * sin( gpGlobals->time * 16 + offset );
		if( blend < 0 ) blend = 0;
		else blend = e->curstate.renderamt;
		break;
	case kRenderFxStrobeFaster:
		blend = 20 * sin( gpGlobals->time * 36 + offset );
		if( blend < 0 ) blend = 0;
		else blend = e->curstate.renderamt;
		break;
	case kRenderFxFlickerSlow:
		blend = 20 * (sin( gpGlobals->time * 2 ) + sin( gpGlobals->time * 17 + offset ));
		if( blend < 0 ) blend = 0;
		else blend = e->curstate.renderamt;
		break;
	case kRenderFxFlickerFast:
		blend = 20 * (sin( gpGlobals->time * 16 ) + sin( gpGlobals->time * 23 + offset ));
		if( blend < 0 ) blend = 0;
		else blend = e->curstate.renderamt;
		break;
	case kRenderFxHologram:
	case kRenderFxDistort:
		VectorCopy( e->origin, tmp );
		VectorSubtract( tmp, RI.vieworg, tmp );
		dist = DotProduct( tmp, RI.vforward );

		// turn off distance fade
		if( e->curstate.renderfx == kRenderFxDistort )
			dist = 1;

		if( dist <= 0 )
		{
			blend = 0;
		}
		else
		{
			e->curstate.renderamt = 180;
			if( dist <= 100 ) blend = e->curstate.renderamt;
			else blend = (int) ((1.0f - ( dist - 100 ) * ( 1.0f / 400.0f )) * e->curstate.renderamt );
			blend += gEngfuncs.COM_RandomLong( -32, 31 );
		}
		break;
	default:
		blend = e->curstate.renderamt;
		break;
	}

	blend = bound( 0, blend, 255 );

	return blend;
}
