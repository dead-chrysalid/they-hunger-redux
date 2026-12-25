// They Hunger Redux inventory.
//
// The player's things stay where the game already keeps them (weapons as
// player items, ammo in m_rgAmmo, consumables in m_rgQuickItems, key items in
// m_rgKeyItems); this file presents them as one ordered inventory, keeps the
// number-key bindings and answers the client's inventory commands.
//
// The order is pickup order: InventorySync appends items the player gained
// since the last frame and drops the ones that ran out, so every way of
// getting an item (pickups, give, level transitions, saves) is covered.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "pm_shared.h"
#include "gamerules.h"
#include "items.h"
#include "skill.h"
#include "shake.h"

extern int gmsgInventory;
extern int gmsgInvPickup;
extern int gmsgItemPickup;

#define INVENTORY_SAVE_VERSION 2 // 2: axes, TNT and the medkit replaced grenades and rats

namespace
{
int KeyItemSlot( int item )
{
	int slot = 0;
	for( int i = 1; i < item && i < INV_COUNT; ++i )
	{
		if( g_InventoryItems[i].kind == INV_KIND_KEY )
			++slot;
	}
	return slot < INV_MAX_KEY_ITEMS ? slot : -1;
}

unsigned int HashBytes( const unsigned char *data, int length )
{
	unsigned int hash = 2166136261u;
	for( int i = 0; i < length; ++i )
		hash = ( hash ^ data[i] ) * 16777619u;
	return hash ? hash : 1u;
}

bool IsWeapon( int item )
{
	const InventoryItemDef *def = InventoryItem( item );
	return def && def->kind == INV_KIND_WEAPON;
}
}

int CBasePlayer::InventoryCount( int item )
{
	const InventoryItemDef *def = InventoryItem( item );
	if( !def )
		return 0;
	switch( def->kind )
	{
	case INV_KIND_WEAPON:
		if( !HasNamedPlayerItem( def->key ))
			return 0;
		if( def->stackAmmo )
		{
			const int index = GetAmmoIndex( def->stackAmmo );
			return index >= 0 ? AmmoInventory( index ) : 0;
		}
		return 1;
	case INV_KIND_AMMO:
	{
		const int index = GetAmmoIndex( def->key );
		return index >= 0 ? AmmoInventory( index ) : 0;
	}
	case INV_KIND_CONSUMABLE:
		return def->quickItem >= 0 && def->quickItem < QUICK_ITEM_COUNT ? m_rgQuickItems[def->quickItem] : 0;
	case INV_KIND_KEY:
	{
		const int slot = KeyItemSlot( item );
		return slot >= 0 ? m_rgKeyItems[slot] : 0;
	}
	}
	return 0;
}

int CBasePlayer::InventoryActiveWeapon( void )
{
	if( !m_pActiveItem )
		return INV_NONE;
	return InventoryFindByKey( INV_KIND_WEAPON, STRING( m_pActiveItem->pev->classname ));
}

void CBasePlayer::InventoryAutoBind( int item )
{
	if( !IsWeapon( item ))
		return;
	for( int i = 0; i < INV_BIND_SLOTS; ++i )
	{
		if( m_rgInvBinds[i] == item )
			return;
	}
	for( int i = 0; i < INV_BIND_SLOTS - 1; ++i ) // keys 1..9; 0 is left for the player
	{
		if( m_rgInvBinds[i] == INV_NONE )
		{
			m_rgInvBinds[i] = item;
			return;
		}
	}
}

void CBasePlayer::InventorySync( BOOL fForce )
{
	if( m_iInvSaveVersion < INVENTORY_SAVE_VERSION )
	{
		// first run (or a save from before the inventory): bind weapons already held
		m_iInvSaveVersion = INVENTORY_SAVE_VERSION;
		m_iInvOrderCount = 0;
		for( int i = 0; i < INV_BIND_SLOTS; ++i )
			m_rgInvBinds[i] = INV_NONE;
	}

	// drop what ran out, keep the rest in order
	int write = 0;
	for( int i = 0; i < m_iInvOrderCount; ++i )
	{
		const int item = m_rgInvOrder[i];
		if( InventoryItem( item ) && InventoryCount( item ) > 0 )
			m_rgInvOrder[write++] = item;
	}
	m_iInvOrderCount = write;

	// append new arrivals
	for( int item = 1; item < INV_COUNT && m_iInvOrderCount < INV_MAX_ORDER; ++item )
	{
		if( InventoryCount( item ) <= 0 )
			continue;
		bool listed = false;
		for( int i = 0; i < m_iInvOrderCount && !listed; ++i )
			listed = m_rgInvOrder[i] == item;
		if( listed )
			continue;
		m_rgInvOrder[m_iInvOrderCount++] = item;
		InventoryAutoBind( item );
	}

	// bindings of consumables that ran out stay: they come back with the next pickup

	// pickup notices: anything that grew since the last frame (not after a load)
	for( int item = 1; item < INV_COUNT; ++item )
	{
		const int count = InventoryCount( item );
		if( m_fInvCountsPrimed && count > m_rgInvLastCount[item] && gmsgInvPickup )
		{
			MESSAGE_BEGIN( MSG_ONE, gmsgInvPickup, NULL, pev );
				WRITE_BYTE( item );
				WRITE_SHORT( Q_min( 32767, count - m_rgInvLastCount[item] ));
			MESSAGE_END();
		}
		m_rgInvLastCount[item] = count;
	}
	m_fInvCountsPrimed = TRUE;

	if( fForce )
		m_iInvClientHash = 0;
	InventorySend();
}

void CBasePlayer::InventorySend( void )
{
	if( !gmsgInventory )
		return;

	unsigned char payload[4 + INV_MAX_ORDER * 3 + INV_BIND_SLOTS + 8];
	int length = 0;
	payload[length++] = (unsigned char)m_iInvOrderCount;
	for( int i = 0; i < m_iInvOrderCount; ++i )
	{
		const int count = Q_max( 0, Q_min( 32767, InventoryCount( m_rgInvOrder[i] )));
		payload[length++] = (unsigned char)m_rgInvOrder[i];
		payload[length++] = (unsigned char)( count & 0xFF );
		payload[length++] = (unsigned char)( count >> 8 );
	}
	for( int i = 0; i < INV_BIND_SLOTS; ++i )
		payload[length++] = (unsigned char)m_rgInvBinds[i];
	payload[length++] = (unsigned char)InventoryActiveWeapon();
	payload[length++] = (unsigned char)INV_NONE; // armed throwable: unused since thrown weapons are weapons
	payload[length++] = (unsigned char)Q_max( 0, Q_min( 255, (int)ceilf( pev->health )));
	payload[length++] = (unsigned char)Q_max( 1, Q_min( 255, (int)pev->max_health ));

	const unsigned int hash = HashBytes( payload, length );
	if( hash == m_iInvClientHash )
		return;
	m_iInvClientHash = hash;

	MESSAGE_BEGIN( MSG_ONE, gmsgInventory, NULL, pev );
		WRITE_BYTE( payload[0] );
		int read = 1;
		for( int i = 0; i < m_iInvOrderCount; ++i )
		{
			WRITE_BYTE( payload[read] );
			WRITE_SHORT( payload[read + 1] | ( payload[read + 2] << 8 ));
			read += 3;
		}
		for( ; read < length; ++read )
			WRITE_BYTE( payload[read] );
	MESSAGE_END();
}

void CBasePlayer::InventoryEquip( int item )
{
	const InventoryItemDef *def = InventoryItem( item );
	if( !def || !IsAlive() || InventoryCount( item ) <= 0 )
		return;
	if( def->kind == INV_KIND_WEAPON && InventoryActiveWeapon() != item )
		SelectItem( def->key );
	InventorySend();
}

// put the weapon in hand away (empty hands)
void CBasePlayer::InventoryHolster( void )
{
	if( !IsAlive() || !m_pActiveItem || IsChainsawMassacreRunning() )
		return;
	ResetAutoaim();
	m_pActiveItem->Holster();
	m_pLastItem = m_pActiveItem;
	m_pActiveItem = NULL;
	pev->viewmodel = iStringNull;
	pev->weaponmodel = iStringNull;
	InventorySend();
}

void CBasePlayer::InventoryUse( int item, BOOL fromMenu )
{
	const InventoryItemDef *def = InventoryItem( item );
	if( !def || !IsAlive() || InventoryCount( item ) <= 0 )
		return;
	if( def->kind != INV_KIND_CONSUMABLE )
	{
		InventoryEquip( item );
		return;
	}
	(void)fromMenu;
	if( item != INV_MEDKIT || pev->health >= pev->max_health )
		return;
	// medkits work at once, in the screen or from the key: no animation.
	// The client plays the sound and the screen effect (after the pause).
	m_rgQuickItems[def->quickItem]--;
	TakeHealth( gSkillData.medkitHeal > 0.0f ? gSkillData.medkitHeal : 75.0f, DMG_GENERIC ); // skill.cfg sk_medkit_heal
	SendQuickItemUpdate( TRUE );
	InventorySync( FALSE );
}

void CBasePlayer::InventoryBind( int item, int slot )
{
	const InventoryItemDef *def = InventoryItem( item );
	if( !def || !def->bindable || slot < 0 || slot >= INV_BIND_SLOTS || InventoryCount( item ) <= 0 )
		return;
	if( m_rgInvBinds[slot] == item )
	{
		m_rgInvBinds[slot] = INV_NONE; // pressing the same key again unbinds
	}
	else
	{
		for( int i = 0; i < INV_BIND_SLOTS; ++i )
		{
			if( m_rgInvBinds[i] == item )
				m_rgInvBinds[i] = INV_NONE;
		}
		m_rgInvBinds[slot] = item;
	}
	InventorySend();
}

void CBasePlayer::InventorySlot( int slot )
{
	if( slot < 0 || slot >= INV_BIND_SLOTS )
		return;
	const int item = m_rgInvBinds[slot];
	if( item == INV_NONE || InventoryCount( item ) <= 0 )
		return;
	InventoryUse( item, FALSE );
}

// The mouse wheel steps through the weapons bound to number keys, in key
// order (1..9, then 0); unbound weapons are only reached from the screen.
void CBasePlayer::InventoryCycleWeapon( int direction )
{
	if( !IsAlive() )
		return;
	int ring[INV_BIND_SLOTS];
	int count = 0;
	for( int slot = 0; slot < INV_BIND_SLOTS; ++slot )
	{
		const int item = m_rgInvBinds[slot];
		if( IsWeapon( item ) && InventoryCount( item ) > 0 )
			ring[count++] = item;
	}
	if( count == 0 )
		return;
	const int active = InventoryActiveWeapon();
	int at = -1;
	for( int i = 0; i < count; ++i )
	{
		if( ring[i] == active )
			at = i;
	}
	int next;
	if( at < 0 )
		next = direction > 0 ? 0 : count - 1;
	else
		next = (( at + ( direction > 0 ? 1 : -1 )) % count + count ) % count;
	if( ring[next] != active )
		InventoryEquip( ring[next] );
}

// Client commands; returns TRUE when handled.
BOOL InventoryClientCommand( CBasePlayer *player, const char *cmd )
{
	if( !player )
		return FALSE;
	if( FStrEq( cmd, "inv_equip" ))
		player->InventoryEquip( atoi( CMD_ARGV( 1 )));
	else if( FStrEq( cmd, "inv_use" ))
		player->InventoryUse( atoi( CMD_ARGV( 1 )), TRUE );
	else if( FStrEq( cmd, "inv_bind" ))
		player->InventoryBind( atoi( CMD_ARGV( 1 )), atoi( CMD_ARGV( 2 )));
	else if( FStrEq( cmd, "inv_slot" ))
		player->InventorySlot( atoi( CMD_ARGV( 1 )));
	else if( FStrEq( cmd, "inv_holster" ))
		player->InventoryHolster();
	else if( FStrEq( cmd, "inv_heal" ))
		player->InventoryUse( INV_MEDKIT, FALSE );
	else if( FStrEq( cmd, "inv_next" ))
		player->InventoryCycleWeapon( 1 );
	else if( FStrEq( cmd, "inv_prev" ))
		player->InventoryCycleWeapon( -1 );
	else if( FStrEq( cmd, "inv_sethealth" ) && CVAR_GET_FLOAT( "sv_cheats" ) != 0.0f )
		player->pev->health = Q_max( 1, atoi( CMD_ARGV( 1 )));
	else if( FStrEq( cmd, "dbg_goto" ) && CVAR_GET_FLOAT( "sv_cheats" ) != 0.0f && CMD_ARGC() >= 4 )
	{
		// scripted checks: dbg_goto <x> <y> <z> [pitch yaw] puts the player there, looking that way
		Vector origin( (float)atof( CMD_ARGV( 1 )), (float)atof( CMD_ARGV( 2 )), (float)atof( CMD_ARGV( 3 )));
		UTIL_SetOrigin( player->pev, origin );
		player->pev->velocity = g_vecZero;
		if( CMD_ARGC() >= 6 )
		{
			extern edict_t *g_pDebugViewPlayer;
			extern Vector g_vecDebugView;
			extern int g_iDebugViewFrames;
			g_pDebugViewPlayer = player->edict();
			g_vecDebugView = Vector( (float)atof( CMD_ARGV( 4 )), (float)atof( CMD_ARGV( 5 )), 0 );
			g_iDebugViewFrames = 3;
		}
	}
	else if( FStrEq( cmd, "dbg_goto_rel" ) && CVAR_GET_FLOAT( "sv_cheats" ) != 0.0f && CMD_ARGC() >= 7 )
	{
		// dbg_goto_rel <targetname> <x> <y> <z> <pitch> <yaw>: in that entity's frame (a moving train)
		CBaseEntity *frame = UTIL_FindEntityByTargetname( NULL, CMD_ARGV( 1 ));
		if( frame )
		{
			Vector f, r, u;
			UTIL_MakeVectorsPrivate( frame->pev->angles, f, r, u );
			const Vector local( (float)atof( CMD_ARGV( 2 )), (float)atof( CMD_ARGV( 3 )), (float)atof( CMD_ARGV( 4 )));
			UTIL_SetOrigin( player->pev, frame->pev->origin + f * local.x - r * local.y + u * local.z );
			player->pev->velocity = g_vecZero;
			extern edict_t *g_pDebugViewPlayer;
			extern Vector g_vecDebugView;
			extern int g_iDebugViewFrames;
			g_pDebugViewPlayer = player->edict();
			g_vecDebugView = Vector( (float)atof( CMD_ARGV( 5 )), frame->pev->angles.y + (float)atof( CMD_ARGV( 6 )), 0 );
			g_iDebugViewFrames = 3;
		}
	}
	else if( FStrEq( cmd, "dbg_fire" ) && CVAR_GET_FLOAT( "sv_cheats" ) != 0.0f )
	{
		// shots along the view, through the player's bullet code (tests impacts and splashes)
		const int shots = CMD_ARGC() > 1 ? Q_max( 1, atoi( CMD_ARGV( 1 ))) : 1;
		for( int i = 0; i < shots; ++i )
		{
			UTIL_MakeVectors( player->pev->v_angle );
			player->FireBulletsPlayer( 1, player->GetGunPosition(), gpGlobals->v_forward, Vector( 0.03f, 0.03f, 0.03f ),
				8192, BULLET_PLAYER_MP5, 8.0f, player->pev, RANDOM_LONG( 0, 255 ), 1 );
		}
	}
	else if( FStrEq( cmd, "dbg_turret" ) && CVAR_GET_FLOAT( "sv_cheats" ) != 0.0f )
	{
		for( CBaseEntity *gun = NULL; ( gun = UTIL_FindEntityByClassname( gun, "mountedgun" )) != NULL; )
		{
			char g[160];
			snprintf( g, sizeof( g ), "dbg_turret: mountedgun %d at %.0f %.0f %.0f yaw %.0f\n", gun->entindex(),
				gun->pev->origin.x, gun->pev->origin.y, gun->pev->origin.z, gun->pev->angles.y );
			g_engfuncs.pfnServerPrint( g );
		}
		CBaseEntity *tank = player->m_pTank;
		char line[256];
		snprintf( line, sizeof( line ), "dbg_turret: tank %d (%s) mounted-flag %d viewmodel '%s' origin %.0f %.0f %.0f\n",
			tank ? tank->entindex() : 0, tank ? STRING( tank->pev->classname ) : "-",
			( player->pev->iuser4 & PM_PLAYER_MOUNTED ) ? 1 : 0, STRING( player->pev->viewmodel ),
			player->pev->origin.x, player->pev->origin.y, player->pev->origin.z );
		g_engfuncs.pfnServerPrint( line );
	}
	else if( FStrEq( cmd, "inv_refresh" ))
		player->InventorySync( TRUE );
	else
		return FALSE;
	return TRUE;
}

// --- key items ---------------------------------------------------------------
//
// item_inventory: a pickup that gives one key item ("item" = its table key),
//   fires "target" when taken.
// trigger_inventory: fired by anything; when the activator holds "item" it
//   fires "target" (and takes the item when spawnflag 1 is set), otherwise it
//   fires "failtarget" and shows "message".

static int FindKeyItem( const char *key )
{
	return InventoryFindByKey( INV_KIND_KEY, key );
}

BOOL CBasePlayer_GiveKeyItem( CBasePlayer *player, int item, int count )
{
	const int slot = KeyItemSlot( item );
	if( !player || slot < 0 || count == 0 )
		return FALSE;
	player->m_rgKeyItems[slot] = Q_max( 0, player->m_rgKeyItems[slot] + count );
	if( count > 0 && gmsgItemPickup )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgItemPickup, NULL, player->pev );
			WRITE_STRING( g_InventoryItems[item].key );
		MESSAGE_END();
	}
	player->InventorySync( FALSE );
	return TRUE;
}

// Behaves like every other item (CItem): it is taken with the use key, falls to the ground, and has the outline. Without a
// "model" it looks like models/items/<item>.glb, or .mdl
class CItemInventory : public CItem
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	BOOL MyTouch( CBasePlayer *pPlayer );
	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	string_t m_iszItem;
};

TYPEDESCRIPTION CItemInventory::m_SaveData[] =
{
	DEFINE_FIELD( CItemInventory, m_iszItem, FIELD_STRING ),
};
IMPLEMENT_SAVERESTORE( CItemInventory, CItem )
LINK_ENTITY_TO_CLASS( item_inventory, CItemInventory )
// item_<key>: the same, without the key "item"
LINK_ENTITY_TO_CLASS( item_fuse, CItemInventory )

void CItemInventory::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "item" ))
	{
		m_iszItem = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CItem::KeyValue( pkvd );
}

void CItemInventory::Precache( void )
{
	if( !pev->model && m_iszItem )
	{
		char path[64];
		snprintf( path, sizeof( path ), "models/items/%s.glb", STRING( m_iszItem ));
		int size = 0;
		byte *data = LOAD_FILE_FOR_ME( path, &size );
		if( data ) FREE_FILE( data );
		else snprintf( path, sizeof( path ), "models/items/%s.mdl", STRING( m_iszItem ));
		pev->model = ALLOC_STRING( path );
	}
	if( pev->model )
		PRECACHE_MODEL( (char *)STRING( pev->model ));
	PRECACHE_SOUND( "items/gunpickup2.wav" );
}

void CItemInventory::Spawn( void )
{
	if( !m_iszItem && !strncmp( STRING( pev->classname ), "item_", 5 ))
	{
		m_iszItem = ALLOC_STRING( STRING( pev->classname ) + 5 );
		pev->classname = MAKE_STRING( "item_inventory" );
	}
	Precache();
	if( pev->model )
		SET_MODEL( ENT( pev ), STRING( pev->model ));
	if( !FindKeyItem( STRING( m_iszItem )))
		ALERT( at_error, "item_inventory: unknown item \"%s\"\n", STRING( m_iszItem ));
	CItem::Spawn();
}

BOOL CItemInventory::MyTouch( CBasePlayer *pPlayer )
{
	const int item = FindKeyItem( STRING( m_iszItem ));
	if( !item || !CBasePlayer_GiveKeyItem( pPlayer, item, 1 ))
		return FALSE;
	EMIT_SOUND( ENT( pPlayer->pev ), CHAN_ITEM, "items/gunpickup2.wav", 1.0f, ATTN_NORM );
	return TRUE;
}

class CTriggerInventory : public CPointEntity
{
public:
	void KeyValue( KeyValueData *pkvd );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	string_t m_iszItem;
	string_t m_iszFailTarget;
};

TYPEDESCRIPTION CTriggerInventory::m_SaveData[] =
{
	DEFINE_FIELD( CTriggerInventory, m_iszItem, FIELD_STRING ),
	DEFINE_FIELD( CTriggerInventory, m_iszFailTarget, FIELD_STRING ),
};
IMPLEMENT_SAVERESTORE( CTriggerInventory, CPointEntity )
LINK_ENTITY_TO_CLASS( trigger_inventory, CTriggerInventory )

void CTriggerInventory::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "item" ))
	{
		m_iszItem = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "failtarget" ))
	{
		m_iszFailTarget = ALLOC_STRING( pkvd->szValue );
		pkvd->fHandled = TRUE;
	}
	else
		CPointEntity::KeyValue( pkvd );
}

void CTriggerInventory::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	CBasePlayer *player = pActivator && pActivator->IsPlayer() ? (CBasePlayer *)pActivator
		: (CBasePlayer *)UTIL_PlayerByIndex( 1 );
	const int item = FindKeyItem( STRING( m_iszItem ));
	if( player && item && player->InventoryCount( item ) > 0 )
	{
		if( pev->spawnflags & 1 )
			CBasePlayer_GiveKeyItem( player, item, -1 );
		SUB_UseTargets( player, USE_TOGGLE, 0 );
		return;
	}
	if( m_iszFailTarget )
		FireTargets( STRING( m_iszFailTarget ), player, this, USE_TOGGLE, 0 );
	if( pev->message && player )
		UTIL_ShowMessage( STRING( pev->message ), player );
}
