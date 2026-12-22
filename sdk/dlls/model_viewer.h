// Look at any model in the game, see model_viewer.cpp
#pragma once

class CBasePlayer;

void ModelViewer_RegisterCommands( void );
BOOL ModelViewer_Command( CBasePlayer *player, const char *command );	// TRUE: it was for the viewer
