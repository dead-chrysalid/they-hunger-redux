#pragma once

// Fire as the player sees and hears it. The server says what burns (sdk/dlls/fire.cpp), the
// renderer draws it (shared/fire_fx.h).
void FireFx_Init( void );
void FireFx_Reset( void );
void FireFx_Frame( void );
void FireFx_Entity( struct cl_entity_s *ent );	// each one before it is drawn
