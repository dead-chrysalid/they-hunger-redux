/*
ref_common.h - Xash3D render dll API
Copyright (C) 2019 a1batross

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/
#pragma once
#if !defined REF_COMMON_H && !defined REF_DLL
#define REF_COMMON_H

#include "ref_api.h"
#include "ragdoll_bridge.h"

#define RP_LOCALCLIENT( e )	((e) != NULL && (e)->index == ( cl.playernum + 1 ) && e->player )

struct ref_state_s
{
	qboolean initialized;

	HINSTANCE hInstance;
	ref_interface_t dllFuncs;
    rd_trace_export ragdollTrace;
    rd_bone_export ragdollBone;
    rd_saveto_export ragdollSaveTo;
    rd_load_export ragdollLoad;

	int numRenderers;
	string shortNames[DEFAULT_RENDERERS_LEN];
	string readableNames[DEFAULT_RENDERERS_LEN];
};

extern struct ref_state_s ref;
extern ref_globals_t refState;

// handy API wrappers
void R_GetTextureParms( int *w, int *h, int texnum );
#define REF_GET_PARM( parm, arg ) ref.dllFuncs.RefGetParm( (parm), (arg) )
#define GL_LoadTextureInternal( name, pic, flags ) ref.dllFuncs.GL_LoadTextureFromBuffer( (name), (pic), (flags), false )
#define GL_UpdateTextureInternal( name, pic, flags ) ref.dllFuncs.GL_LoadTextureFromBuffer( (name), (pic), (flags), true )
#define R_GetBuiltinTexture( name ) ref.dllFuncs.GL_LoadTexture( (name), 0, 0, 0 )

void GL_RenderFrame( const struct ref_viewpass_s *rvp );

// common engine and renderer cvars
extern convar_t	*r_decals;
extern convar_t	*r_adjust_fov;
extern convar_t *gl_clear;

qboolean R_Init( void );
void R_Shutdown( void );
void R_UpdateRefState( void );

// Developer-only RT live editor bridge. These helpers are safe when the
// selected renderer does not implement the editor callbacks.
qboolean R_RTEditorSetEnabled( qboolean enabled );
qboolean R_RTEditorToggleMode( int mode );
qboolean R_RTEditorHandleInput( const ref_editor_event_t *event );
void R_RTEditorGetStatus( ref_editor_status_t *status );
void R_RTEditorValidateState( void );

extern triangleapi_t gTriApi;

#endif // REF_COMMON_H
