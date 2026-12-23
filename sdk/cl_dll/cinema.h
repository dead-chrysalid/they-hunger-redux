// The seat of a scene (dlls/cinema.cpp), seen by the client
#pragma once
struct ref_params_s;
void Cinema_HookMessages( void );
void Cinema_Reset( void );
bool Cinema_Seated( void );
void Cinema_View( struct ref_params_s *params );	// after everything else has set the view
