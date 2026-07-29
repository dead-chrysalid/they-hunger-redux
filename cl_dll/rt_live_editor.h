#pragma once

struct usercmd_s;
struct ref_params_s;

// Client-side half of the developer RT live editor. Coordination with the
// renderer intentionally uses shared cvars so CLDLL_INTERFACE_VERSION remains
// unchanged.
bool RTEditor_IsActive();
bool RTEditor_IsWorkspaceOpen();
bool RTEditor_IsMapModeActive();
void RTEditor_CreateMove( float frametime, usercmd_s *cmd );
void RTEditor_OverrideView( ref_params_s *params );
void RTEditor_UpdateVGUI();
