#include "hud.h"
#include "cl_util.h"
#include "rt_live_editor.h"

#include "usercmd.h"
#include "ref_params.h"
#include "cl_entity.h"
#include "const.h"

#if USE_VGUI
#include "vgui_TeamFortressViewport.h"
#endif

namespace
{
struct EditorCameraState
{
	bool active{};
	bool viewModelHidden{};
	bool drawViewModelOverridden{};
	bool vguiHidden{};
	float mapSerial{};
	float mode{};
	float savedDrawViewModel{};
	vec3_t angles{};
	cl_entity_t *hiddenViewModel{};
	int savedViewModelEffects{};
};

EditorCameraState g_editorCamera;

float EditorCvar( const char *name )
{
	return gEngfuncs.pfnGetCvarFloat ? gEngfuncs.pfnGetCvarFloat( name ) : 0.0f;
}

void RestoreViewModel()
{
	if( g_editorCamera.viewModelHidden && g_editorCamera.hiddenViewModel )
		g_editorCamera.hiddenViewModel->curstate.effects = g_editorCamera.savedViewModelEffects;
	if( g_editorCamera.drawViewModelOverridden )
		gEngfuncs.Cvar_SetValue( "r_drawviewmodel", g_editorCamera.savedDrawViewModel );

	g_editorCamera.viewModelHidden = false;
	g_editorCamera.hiddenViewModel = nullptr;
	g_editorCamera.drawViewModelOverridden = false;
}

void UpdateActivation()
{
	const bool requested = EditorCvar( "rt_editor_active" ) > 0.5f;
	const float mapSerial = EditorCvar( "rt_editor_map_serial" );
	const float editorMode = EditorCvar( "rt_editor_mode" );

	if( requested && !g_editorCamera.active )
	{
		g_editorCamera = {};
		g_editorCamera.active = true;
		g_editorCamera.mapSerial = mapSerial;
		g_editorCamera.mode = editorMode;
		gEngfuncs.GetViewAngles( g_editorCamera.angles );
	}
	else if( !requested && g_editorCamera.active )
	{
		RestoreViewModel();
		g_editorCamera.active = false;
	}
	else if( requested && mapSerial != g_editorCamera.mapSerial )
	{
		g_editorCamera.mapSerial = mapSerial;
		gEngfuncs.GetViewAngles( g_editorCamera.angles );
		RestoreViewModel();
	}
	else if( requested && editorMode != g_editorCamera.mode )
	{
		g_editorCamera.mode = editorMode;
		gEngfuncs.GetViewAngles( g_editorCamera.angles );
		RestoreViewModel();
	}
}

void HideViewModel()
{
	cl_entity_t *viewModel = gEngfuncs.GetViewModel ? gEngfuncs.GetViewModel() : nullptr;
	if( viewModel &&
		( !g_editorCamera.viewModelHidden || g_editorCamera.hiddenViewModel != viewModel ) )
	{
		if( g_editorCamera.viewModelHidden && g_editorCamera.hiddenViewModel )
			g_editorCamera.hiddenViewModel->curstate.effects = g_editorCamera.savedViewModelEffects;
		g_editorCamera.hiddenViewModel = viewModel;
		g_editorCamera.savedViewModelEffects = viewModel->curstate.effects;
		g_editorCamera.viewModelHidden = true;
	}
	if( viewModel )
		viewModel->curstate.effects |= EF_NODRAW;

	if( !g_editorCamera.drawViewModelOverridden )
	{
		g_editorCamera.savedDrawViewModel = EditorCvar( "r_drawviewmodel" );
		g_editorCamera.drawViewModelOverridden = true;
	}
	gEngfuncs.Cvar_SetValue( "r_drawviewmodel", 0.0f );
}
}

bool RTEditor_IsActive()
{
	return EditorCvar( "rt_editor_active" ) > 0.5f;
}

bool RTEditor_IsWorkspaceOpen()
{
	return RTEditor_IsActive() && EditorCvar( "rt_editor_workspace" ) > 0.5f;
}

bool RTEditor_IsMapModeActive()
{
	return RTEditor_IsActive() && EditorCvar( "rt_editor_mode" ) < 1.5f;
}

void RTEditor_CreateMove( float frametime, usercmd_s *cmd )
{
	(void)frametime;
	if( !cmd )
		return;

	UpdateActivation();
	if( !g_editorCamera.active )
		return;

	const bool workspaceOpen = RTEditor_IsWorkspaceOpen();
	if( workspaceOpen )
	{
		// Releasing the OS cursor is not enough to stop every input backend from
		// changing the client angles. Pin them while the workspace owns input.
		gEngfuncs.SetViewAngles( g_editorCamera.angles );
	}
	else
	{
		vec3_t liveAngles;
		gEngfuncs.GetViewAngles( liveAngles );
		VectorCopy( liveAngles, g_editorCamera.angles );
	}

	if( !workspaceOpen )
	{
		float localForward = cmd->forwardmove;
		float localSide = cmd->sidemove;
		float localUp = cmd->upmove;
		if( cmd->buttons & IN_JUMP ) localUp += 400.0f;
		if( cmd->buttons & IN_DUCK ) localUp -= 400.0f;

		const float length = sqrt( localForward * localForward + localSide * localSide + localUp * localUp );
		if( length > 0.001f )
		{
			float speed = Q_max( 1.0f, EditorCvar( "rt_editor_speed" ) );
			if( cmd->buttons & IN_RUN ) speed *= 4.0f;
			cmd->forwardmove = localForward / length * speed;
			cmd->sidemove = localSide / length * speed;
			cmd->upmove = localUp / length * speed;
		}
		else
		{
			cmd->forwardmove = cmd->sidemove = cmd->upmove = 0.0f;
		}
	}
	else
	{
		cmd->forwardmove = cmd->sidemove = cmd->upmove = 0.0f;
	}

	// Noclip consumes the movement axes directly; suppress all gameplay actions.
	cmd->buttons = 0;
	cmd->impulse = 0;
	cmd->weaponselect = 0;
	cmd->impact_index = 0;
	VectorClear( cmd->impact_position );
	VectorCopy( g_editorCamera.angles, cmd->viewangles );
}

void RTEditor_OverrideView( ref_params_s *params )
{
	if( !params )
		return;

	UpdateActivation();
	if( !g_editorCamera.active )
		return;

	if( RTEditor_IsWorkspaceOpen() )
	{
		// Pin the rendered view as well as the command angles. This covers input
		// backends that update view state outside the normal CreateMove path.
		VectorCopy( g_editorCamera.angles, params->viewangles );
		VectorCopy( g_editorCamera.angles, params->cl_viewangles );
		AngleVectors( params->viewangles, params->forward, params->right, params->up );
		gEngfuncs.SetViewAngles( g_editorCamera.angles );
	}
	// cl_devmode_viewmodel keeps the weapon visible, e.g. to tune the aim pose
	if( RTEditor_IsMapModeActive() && EditorCvar( "cl_devmode_viewmodel" ) <= 0.0f )
		HideViewModel();
	else
		RestoreViewModel();
}

void RTEditor_UpdateVGUI()
{
	UpdateActivation();
#if USE_VGUI
	const bool shouldHide = RTEditor_IsMapModeActive();
	if( gViewPort && shouldHide != g_editorCamera.vguiHidden )
	{
		gViewPort->setVisible( !shouldHide );
		g_editorCamera.vguiHidden = shouldHide;
	}
#endif
}
