// Corpse loot: pickups that a layout put inside a dead body (monster_*_dead)
// are hidden in it instead of poking out of the model. The corpse takes the
// item outline and Use hands over everything it holds.
//
// A hidden item keeps pev->owner on its corpse (owner is saved, so the link
// survives save/restore) and EF_NODRAW / SOLID_NOT. If the corpse is gone
// (gibbed), the item comes back where it lies.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "corpse_loot.h"

#include <string.h>

namespace
{
const float LOOT_ATTACH_RADIUS = 28.0f; // horizontal: the item sits inside the body
const float LOOT_ATTACH_HEIGHT = 48.0f;
const float LOOT_SEARCH_RADIUS = 72.0f;

BOOL IsLootClass( const char *classname )
{
	if( !classname )
		return FALSE;
	if( !strnicmp( classname, "weapon_", 7 ) || !strnicmp( classname, "ammo_", 5 ))
		return TRUE;
	static const char *items[] = { "item_healthkit", "item_medkit", "item_battery" };
	for( int i = 0; i < (int)ARRAYSIZE( items ); ++i )
	{
		if( !stricmp( classname, items[i] ))
			return TRUE;
	}
	return FALSE;
}

BOOL IsCorpseEdict( edict_t *edict )
{
	if( FNullEnt( edict ) || edict->free || !edict->pvPrivateData )
		return FALSE;
	const char *classname = STRING( edict->v.classname );
	const size_t length = strlen( classname );
	if( length > 5 && !stricmp( classname + length - 5, "_dead" ))
		return !strnicmp( classname, "monster_", 8 ) || !strnicmp( classname, "einar_", 6 );
	return FALSE;
}

BOOL IsHiddenLoot( CBaseEntity *item )
{
	if( !item || !( item->pev->effects & EF_NODRAW ) || item->pev->solid != SOLID_NOT ||
		item->pev->movetype != MOVETYPE_NONE || !FNullEnt( item->pev->aiment ) ||
		FNullEnt( item->pev->owner ) || ( item->pev->flags & FL_KILLME ) ||
		!IsLootClass( STRING( item->pev->classname )))
	{
		return FALSE;
	}
	// Never touch weapons carried by a player or packed in a weaponbox.
	if( FBitSet( item->pev->owner->v.flags, FL_CLIENT ) ||
		FClassnameIs( item->pev->owner, "weaponbox" ))
	{
		return FALSE;
	}
	return TRUE;
}

void HideInCorpse( CBaseEntity *item, CBaseEntity *corpse )
{
	item->pev->owner = corpse->edict();
	item->pev->effects |= EF_NODRAW;
	item->pev->solid = SOLID_NOT;
	item->pev->movetype = MOVETYPE_NONE;
	item->pev->velocity = g_vecZero;
	item->pev->nextthink = 0.0f;
	UTIL_SetOrigin( item->pev, item->pev->origin ); // relink without the trigger
}

void Reveal( CBaseEntity *item )
{
	item->pev->owner = NULL;
	item->pev->effects &= ~EF_NODRAW;
	item->pev->solid = SOLID_TRIGGER;
	item->pev->movetype = MOVETYPE_TOSS;
	UTIL_SetOrigin( item->pev, item->pev->origin );
}

// items of this corpse, oldest first; orphans (corpse gone) are revealed on the way
int CollectLoot( CBaseEntity *corpse, CBaseEntity **out, int maximum )
{
	int count = 0;
	CBaseEntity *entity = NULL;
	while( ( entity = UTIL_FindEntityInSphere( entity, corpse->pev->origin, LOOT_SEARCH_RADIUS )) != NULL )
	{
		if( !IsHiddenLoot( entity ))
			continue;
		if( !IsCorpseEdict( entity->pev->owner ) || ( entity->pev->owner->v.effects & EF_NODRAW ))
		{
			if( entity->pev->owner->free || !entity->pev->owner->pvPrivateData ||
				( IsCorpseEdict( entity->pev->owner ) && ( entity->pev->owner->v.effects & EF_NODRAW )))
			{
				Reveal( entity );
			}
			continue;
		}
		if( entity->pev->owner != corpse->edict() )
			continue;
		if( count < maximum )
			out[count++] = entity;
	}
	return count;
}
}

void CorpseLoot_AttachMapItems( void )
{
	int attached = 0;
	for( int i = 1; i < gpGlobals->maxEntities; ++i )
	{
		edict_t *corpseEdict = INDEXENT( i );
		if( !IsCorpseEdict( corpseEdict ))
			continue;
		CBaseEntity *corpse = CBaseEntity::Instance( corpseEdict );
		if( !corpse || ( corpse->pev->effects & EF_NODRAW ))
			continue;
		CBaseEntity *entity = NULL;
		while( ( entity = UTIL_FindEntityInSphere( entity, corpse->pev->origin, LOOT_SEARCH_RADIUS )) != NULL )
		{
			if( !IsLootClass( STRING( entity->pev->classname )) || entity->pev->owner ||
				( entity->pev->effects & EF_NODRAW ) || ( entity->pev->flags & FL_KILLME ))
				continue;
			const Vector offset = entity->pev->origin - corpse->pev->origin;
			if( offset.Length2D() > LOOT_ATTACH_RADIUS || fabs( offset.z ) > LOOT_ATTACH_HEIGHT )
				continue;
			HideInCorpse( entity, corpse );
			attached++;
		}
	}
	if( attached )
		ALERT( at_console, "corpse loot: %d items hidden in bodies\n", attached );
}

BOOL CorpseLoot_HasLoot( CBaseEntity *corpse )
{
	if( !corpse || !IsCorpseEdict( corpse->edict() ) || ( corpse->pev->effects & EF_NODRAW ))
		return FALSE;
	CBaseEntity *loot[1];
	return CollectLoot( corpse, loot, 1 ) > 0;
}

BOOL CorpseLoot_Take( CBasePlayer *player, CBaseEntity *corpse )
{
	if( !player || !CorpseLoot_HasLoot( corpse ))
		return FALSE;
	CBaseEntity *loot[16];
	const int count = CollectLoot( corpse, loot, (int)ARRAYSIZE( loot ));
	int taken = 0;
	for( int i = 0; i < count; ++i )
	{
		CBaseEntity *item = loot[i];
		Reveal( item );
		item->InteractionUse( player );
		const BOOL gone = ( item->pev->flags & FL_KILLME ) || item->pev->owner == player->edict() ||
			item->pev->aiment == player->edict() || ( item->pev->effects & EF_NODRAW );
		if( gone )
			taken++;
		else
			HideInCorpse( item, corpse ); // couldn't carry it: it stays in the body
	}
	if( !taken )
		EMIT_SOUND( player->edict(), CHAN_ITEM, "common/wpn_denyselect.wav", 0.4f, ATTN_NORM );
	return taken > 0;
}
