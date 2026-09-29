#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "weapons.h"
#include "monsters.h"
#include "guide_progress.h"

namespace
{
struct GuideEnemyClass
{
	const char *classname;
	int index;
};

const GuideEnemyClass g_GuideEnemyClasses[] =
{
	{ "monster_zombie", 0 },
	{ "monster_zombie_fresh", 1 },
	{ "monster_barney", 2 },
	{ "monster_headcrab", 3 },
	{ "monster_leech", 4 },
	{ "monster_snark", 5 },
	{ "monster_barnacle", 6 },
	{ "monster_ichthyosaur", 7 },
	{ "monster_houndeye", 8 },
	{ "monster_bullchicken", 9 },
	{ "monster_human_grunt", 10 },
	{ "monster_alien_grunt", 11 },
	{ "monster_alien_slave", 12 },
	{ "monster_vortigaunt", 12 },
	{ "einar_hand", 13 },
	{ "monster_th_chicken", 14 },
	{ "monster_th_zombiebull", 15 },
	{ "monster_th_babykelly", 16 },
	{ "monster_th_megasquid", 17 },
	{ "monster_th_cyberfranklin", 18 },
	{ "monster_th_boss", 19 },
	{ "monster_apache", 20 },
};

int GuideEnemyIndexForClassname( const char *classname )
{
	if( !classname )
		return -1;

	for( size_t i = 0; i < ARRAYSIZE( g_GuideEnemyClasses ); ++i )
	{
		if( FStrEq( classname, g_GuideEnemyClasses[i].classname ) )
			return g_GuideEnemyClasses[i].index;
	}
	return -1;
}

CBasePlayer *GuideKillingPlayer( entvars_t *attacker )
{
	if( FNullEnt( attacker ) )
		return NULL;

	CBaseEntity *entity = CBaseEntity::Instance( attacker );
	if( entity && entity->IsPlayer() )
		return static_cast<CBasePlayer *>( entity );

	if( attacker->owner )
	{
		entity = CBaseEntity::Instance( attacker->owner );
		if( entity && entity->IsPlayer() )
			return static_cast<CBasePlayer *>( entity );
	}
	return NULL;
}
}

void GuideProgress_NotifyEnemyKilled( entvars_t *victim, entvars_t *attacker )
{
	if( !victim )
		return;

	const int index = GuideEnemyIndexForClassname( STRING( victim->classname ) );
	CBasePlayer *player = GuideKillingPlayer( attacker );
	if( index < 0 || !player )
		return;

	// The lethal-damage hook runs before Killed(). Do not reward corpse damage.
	CBaseEntity *entity = CBaseEntity::Instance( victim );
	CBaseMonster *monster = entity ? entity->MyMonsterPointer() : NULL;
	if( victim->deadflag == DEAD_NO && ( !monster || !monster->HasMemory( bits_MEMORY_KILLED ) ) &&
		player->IsAlive() && player->IsChainsawMassacreActive() )
	{
		const int ammo = static_cast<CChainsaw *>( player->m_pActiveItem )->m_iPrimaryAmmoType;
		if( ammo >= 0 ) player->m_rgAmmo[ammo] = Q_min( URANIUM_MAX_CARRY, player->m_rgAmmo[ammo] + 10 );
		player->pev->health = Q_max( player->pev->health, Q_min( player->pev->max_health, player->pev->health + 40.0f ) );
	}
	if( !gmsgGuideUnlock ) return;
	MESSAGE_BEGIN( MSG_ONE, gmsgGuideUnlock, NULL, player->pev );
		WRITE_BYTE( GUIDE_UNLOCK_ENEMY );
		WRITE_BYTE( index );
	MESSAGE_END();
}

