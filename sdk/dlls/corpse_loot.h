#pragma once
#if !defined( CORPSE_LOOT_H )
#define CORPSE_LOOT_H

// Pickups lying inside dead bodies (monster_*_dead), see corpse_loot.cpp.
void CorpseLoot_AttachMapItems( void );                        // after a fresh map load
BOOL CorpseLoot_HasLoot( class CBaseEntity *corpse );          // outline + Use target
BOOL CorpseLoot_Take( class CBasePlayer *player, class CBaseEntity *corpse ); // Use

#endif
