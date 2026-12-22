// Consumables counted on the player (m_rgQuickItems). Only medkits are left:
// they are used at once from the inventory or the heal key (inventory.cpp),
// with no animation. Thrown weapons (TNT) are weapons with ammo (tnt.cpp).

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"

extern int gmsgItemPickup;

#define MEDKIT_WORLD_MODEL "models/weapons/world/w_medkit.mdl"
#define MEDKIT_LIMIT 99

class CMedkitPickup : public CBasePlayerAmmo
{
public:
	void Spawn( void );
	void Precache( void );
	BOOL AddAmmo( CBaseEntity *other );
	int InteractionKind( CBasePlayer *pPlayer );
};

LINK_ENTITY_TO_CLASS( item_medkit, CMedkitPickup )
// map compatibility: every older healing pickup is a medkit now
LINK_ENTITY_TO_CLASS( item_adrenaline, CMedkitPickup )
LINK_ENTITY_TO_CLASS( item_healthkit, CMedkitPickup )
LINK_ENTITY_TO_CLASS( weapon_syringe, CMedkitPickup )
LINK_ENTITY_TO_CLASS( weapon_th_medkit, CMedkitPickup )

void CMedkitPickup::Precache( void )
{
	PRECACHE_MODEL( MEDKIT_WORLD_MODEL );
	PRECACHE_SOUND( "items/gunpickup2.wav" );
}

void CMedkitPickup::Spawn( void )
{
	pev->classname = MAKE_STRING( "item_medkit" );
	Precache();
	SET_MODEL( ENT( pev ), MEDKIT_WORLD_MODEL );
	CBasePlayerAmmo::Spawn();
}

BOOL CMedkitPickup::AddAmmo( CBaseEntity *other )
{
	if( !other || !other->IsPlayer() )
		return FALSE;
	return ( (CBasePlayer *)other )->GiveQuickItem( QUICK_ITEM_MEDKIT, 1 );
}

int CMedkitPickup::InteractionKind( CBasePlayer *pPlayer )
{
	(void)pPlayer;
	return ( pev->effects & EF_NODRAW ) ? INTERACTION_NONE : INTERACTION_MEDKIT;
}

// The evil rats are gone: their pickups no longer spawn.
class CRemovedPickup : public CBaseEntity
{
public:
	void Spawn( void ) { REMOVE_ENTITY( ENT( pev )); }
};

LINK_ENTITY_TO_CLASS( item_evilrat, CRemovedPickup )
LINK_ENTITY_TO_CLASS( weapon_rat, CRemovedPickup )
LINK_ENTITY_TO_CLASS( weapon_snark, CRemovedPickup )

BOOL CBasePlayer::GiveQuickItem( int item, int count )
{
	if( item < 0 || item >= QUICK_ITEM_COUNT || count <= 0 )
		return FALSE;
	const int oldCount = m_rgQuickItems[item];
	m_rgQuickItems[item] = Q_min( MEDKIT_LIMIT, oldCount + count );
	if( m_rgQuickItems[item] == oldCount )
		return FALSE;
	SendQuickItemUpdate( TRUE );
	if( gmsgItemPickup )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgItemPickup, NULL, pev );
			WRITE_STRING( "item_medkit" );
		MESSAGE_END();
	}
	return TRUE;
}

// "ItemSlot": byte selected (always the medkit), then one count byte per quick item
// (the client message still has room for three).
void CBasePlayer::SendQuickItemUpdate( BOOL force )
{
	if( !gmsgItemSlot )
		return;
	BOOL changed = FALSE;
	for( int i = 0; i < QUICK_ITEM_COUNT; ++i )
		changed = changed || m_rgClientQuickItems[i] != m_rgQuickItems[i];
	if( !force && !changed )
		return;

	MESSAGE_BEGIN( MSG_ONE, gmsgItemSlot, NULL, pev );
		WRITE_BYTE( QUICK_ITEM_MEDKIT );
		for( int i = 0; i < 3; ++i )
			WRITE_BYTE( i < QUICK_ITEM_COUNT ? Q_max( 0, Q_min( 255, m_rgQuickItems[i] )) : 0 );
	MESSAGE_END();

	for( int i = 0; i < QUICK_ITEM_COUNT; ++i )
		m_rgClientQuickItems[i] = m_rgQuickItems[i];
}
