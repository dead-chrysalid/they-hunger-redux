// Lua scripts for maps, see script.cpp and docs/lua-scripting.md
#pragma once

class CBaseEntity;
class CSave;
class CRestore;

void Script_RegisterCommands( void );
void Script_MapStarted( void );	// everything is spawned or restored
void Script_MapEnded( void );
void Script_Frame( void );
void Script_NewGame( void );
void Script_SaveCampaign( CSave &save );
void Script_RestoreCampaign( CRestore &restore );
// something in the map fires this name
void Script_Fired( const char *name, CBaseEntity *activator, int useType, float value );
