#pragma once

// mapfixes/<map>.txt: small per-map entity edits made as a fresh map loads (never on a restore)
//   spawn <classname> key=value ...     values use ',' for spaces: origin=1,2,3
//   remove <targetname|classname> <name>
class CBaseEntity;

void MapFix_BeginMap( void );
void MapFix_EndMap( void );
// tools/bsp-to-glb.py puts the pickups and fixes of the original into the map: a map that took its name has them already
void MapFix_Converted( const char *original );
BOOL MapFix_IsInMap( void );
BOOL MapFix_RemovesMapEntity( CBaseEntity *entity );
