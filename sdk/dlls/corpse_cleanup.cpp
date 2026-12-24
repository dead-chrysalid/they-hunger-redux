// A big map is never left, so its dead would pile up for hours. Ragdolls are sent and drawn wherever they lie, and there is
// room for a limited number of them. When there are more than sv_corpses, the oldest ones go that nobody can see and
// that nobody needs: nothing to take from them, no name that a script could ask for.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "gamerules.h"
#include "corpse_loot.h"

#include <algorithm>
#include <vector>

cvar_t sv_corpses = { "sv_corpses", "40", FCVAR_SERVER | FCVAR_ARCHIVE };

#define CORPSE_NEAR	1536.0f

static BOOL Seen( CBaseEntity *player, CBaseEntity *corpse )
{
	const Vector to = corpse->Center() - player->EyePosition();
	if( to.Length() < CORPSE_NEAR )
		return TRUE;
	TraceResult tr;
	for( int i = 0; i < 3; i++ )
	{
		UTIL_TraceLine( player->EyePosition(), corpse->Center() + Vector( 0, 0, 24.0f * i ), ignore_monsters, player->edict(), &tr );
		if( tr.flFraction == 1.0f )
			return TRUE;
	}
	return FALSE;
}

void CorpseCleanup_Frame( void )
{
	static float next;

	if( next > gpGlobals->time + 5.0f )
		next = 0;	// another map
	if( gpGlobals->time < next || sv_corpses.value <= 0 || g_pGameRules->IsMultiplayer() )
		return;
	next = gpGlobals->time + 1.0f;

	CBaseEntity *player = UTIL_PlayerByIndex( 1 );
	if( !player )
		return;

	std::vector<CBaseMonster *> dead;
	edict_t *edict = INDEXENT( 1 );
	for( int i = 1; i < gpGlobals->maxEntities && edict; i++, edict++ )
	{
		if( edict->free || !( edict->v.flags & FL_MONSTER ) || edict->v.deadflag < DEAD_DEAD || ( edict->v.flags & FL_KILLME ))
			continue;
		CBaseEntity *entity = CBaseEntity::Instance( edict );
		CBaseMonster *monster = entity ? entity->MyMonsterPointer() : NULL;
		if( monster && monster->m_fRagdoll )
			dead.push_back( monster );
	}
	int many = (int)dead.size() - (int)sv_corpses.value;
	if( many <= 0 )
		return;

	std::sort( dead.begin(), dead.end(), []( CBaseMonster *a, CBaseMonster *b ) { return a->m_flRagdollTime < b->m_flRagdollTime; } );
	int gone = 0;
	for( CBaseMonster *corpse : dead )
	{
		if( many <= 0 || gone >= 4 )	// a few in a second
			break;
		if( !FStringNull( corpse->pev->targetname ) || CorpseLoot_HasLoot( corpse ) || Seen( player, corpse ))
			continue;
		UTIL_Remove( corpse );
		many--;
		gone++;
	}
	if( gone )
		ALERT( at_aiconsole, "corpses: %d taken away, %d left\n", gone, (int)dead.size() - gone );
}
