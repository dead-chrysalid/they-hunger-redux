// Quick-use item inventory for They Still Hunger.
//
// Items are deliberately not weapons: selecting or using one never changes the
// active weapon. The server swaps only the displayed viewmodel for the duration
// of the single use animation, then restores the weapon's exact visual state.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"
#include "shake.h"

namespace
{
const char *QuickItemViewModel( int item )
{
	switch( item )
	{
	case QUICK_ITEM_ADRENALINE: return "models/weapons/view/v_adrenaline.mdl";
	case QUICK_ITEM_GRENADE: return "models/weapons/view/v_grenade.mdl";
	case QUICK_ITEM_EVIL_RAT: return "models/weapons/view/v_throw_general.mdl";
	default: return NULL;
	}
}

const char *QuickItemWorldModel( int item )
{
	switch( item )
	{
	case QUICK_ITEM_ADRENALINE: return "models/weapons/world/w_adrenaline.mdl";
	case QUICK_ITEM_GRENADE: return "models/weapons/world/w_grenade.mdl";
	case QUICK_ITEM_EVIL_RAT: return "models/weapons/world/w_rat.mdl";
	default: return NULL;
	}
}

int QuickItemLimit( int item )
{
	return item == QUICK_ITEM_EVIL_RAT ? 5 : 10;
}

float QuickItemDuration( int item )
{
	switch( item )
	{
	// Durations come directly from the supplied MDL sequence tables.
	case QUICK_ITEM_ADRENALINE: return 2.160f; // 55 frames at 25 fps
	case QUICK_ITEM_GRENADE: return 1.633f; // 50 frames at 30 fps
	default: return 0.833f; // 26 frames at 30 fps
	}
}

void SendQuickItemAnimation( CBasePlayer *player, int animation )
{
	player->pev->weaponanim = animation;
	MESSAGE_BEGIN( MSG_ONE, SVC_WEAPONANIM, NULL, player->pev );
		WRITE_BYTE( animation );
		WRITE_BYTE( 0 );
	MESSAGE_END();
}
}

class CQuickItemPickup : public CBasePlayerAmmo
{
public:
	void Spawn( void );
	void Precache( void );
	BOOL AddAmmo( CBaseEntity *other );

private:
	int ItemType( void ) const;
};

LINK_ENTITY_TO_CLASS( item_adrenaline, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( item_grenade, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( item_evilrat, CQuickItemPickup )

// Map compatibility. These entities now feed the item slot instead of creating
// selectable legacy weapons.
LINK_ENTITY_TO_CLASS( item_healthkit, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_syringe, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_th_medkit, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_handgrenade, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_satchel, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_dynamite, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_tnt, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_c4, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_tripmine, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_rpg, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_snark, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( weapon_rat, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( ammo_ARgrenades, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( ammo_mp5grenades, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( ammo_rpgclip, CQuickItemPickup )
LINK_ENTITY_TO_CLASS( ammo_detpack, CQuickItemPickup )

int CQuickItemPickup::ItemType( void ) const
{
	const char *classname = STRING( pev->classname );
	if( FStrEq( classname, "item_evilrat" ) || FStrEq( classname, "weapon_snark" ) ||
		FStrEq( classname, "weapon_rat" ) )
		return QUICK_ITEM_EVIL_RAT;
	if( FStrEq( classname, "item_grenade" ) || FStrEq( classname, "weapon_handgrenade" ) ||
		FStrEq( classname, "weapon_satchel" ) || FStrEq( classname, "weapon_dynamite" ) ||
		FStrEq( classname, "weapon_tnt" ) || FStrEq( classname, "weapon_c4" ) ||
		FStrEq( classname, "weapon_tripmine" ) || FStrEq( classname, "weapon_rpg" ) ||
		FStrEq( classname, "ammo_ARgrenades" ) || FStrEq( classname, "ammo_mp5grenades" ) ||
		FStrEq( classname, "ammo_rpgclip" ) || FStrEq( classname, "ammo_detpack" ) )
		return QUICK_ITEM_GRENADE;
	return QUICK_ITEM_ADRENALINE;
}

void CQuickItemPickup::Precache( void )
{
	const char *model = QuickItemWorldModel( ItemType() );
	if( model )
		PRECACHE_MODEL( (char *)model );
	PRECACHE_MODEL( "models/weapons/view/v_adrenaline.mdl" );
	PRECACHE_MODEL( "models/weapons/view/v_grenade.mdl" );
	PRECACHE_MODEL( "models/weapons/view/v_throw_general.mdl" );
	UTIL_PrecacheOther( "monster_snark" );
	PRECACHE_SOUND( "weapons/adrenaline/inject.wav" );
	PRECACHE_SOUND( "weapons/grenade/pinpull.wav" );
	PRECACHE_SOUND( "items/gunpickup2.wav" );
}

void CQuickItemPickup::Spawn( void )
{
	Precache();
	SET_MODEL( ENT( pev ), QuickItemWorldModel( ItemType() ) );
	CBasePlayerAmmo::Spawn();
}

BOOL CQuickItemPickup::AddAmmo( CBaseEntity *other )
{
	if( !other || !other->IsPlayer() )
		return FALSE;
	return ( (CBasePlayer *)other )->GiveQuickItem( ItemType(), 1 );
}

BOOL CBasePlayer::GiveQuickItem( int item, int count )
{
	if( item < 0 || item >= QUICK_ITEM_COUNT || count <= 0 )
		return FALSE;
	const int oldCount = m_rgQuickItems[item];
	m_rgQuickItems[item] = Q_min( QuickItemLimit( item ), oldCount + count );
	if( m_rgQuickItems[item] == oldCount )
		return FALSE;
	SendQuickItemUpdate( TRUE );
	return TRUE;
}

void CBasePlayer::CycleQuickItem( void )
{
	if( !IsAlive() || m_flQuickItemEnd > 0.0f )
	{
		SendQuickItemUpdate( TRUE );
		return;
	}
	m_iSelectedQuickItem = ( m_iSelectedQuickItem + 1 ) % QUICK_ITEM_COUNT;
	SendQuickItemUpdate( TRUE );
}

void CBasePlayer::UseSelectedQuickItem( void )
{
	if( !IsAlive() || m_flQuickItemEnd > 0.0f || m_iSelectedQuickItem < 0 ||
		m_iSelectedQuickItem >= QUICK_ITEM_COUNT || m_rgQuickItems[m_iSelectedQuickItem] <= 0 ||
		m_flNextAttack > UTIL_WeaponTimeBase() )
		return;

	const int item = m_iSelectedQuickItem;
	if( item == QUICK_ITEM_ADRENALINE && pev->health >= pev->max_health )
		return;
	const char *viewModel = QuickItemViewModel( item );
	if( !viewModel )
		return;

	m_iszQuickItemRestoreViewmodel = pev->viewmodel;
	m_iszQuickItemRestoreWeaponmodel = pev->weaponmodel;
	m_iQuickItemRestoreAnim = pev->weaponanim;
	pev->viewmodel = MAKE_STRING( viewModel );
	pev->weaponmodel = 0;
	SendQuickItemAnimation( this, 0 );
	m_rgQuickItems[item]--;
	m_flQuickItemEnd = gpGlobals->time + QuickItemDuration( item );
	m_flNextAttack = UTIL_WeaponTimeBase() + QuickItemDuration( item );
	SetAnimation( PLAYER_ATTACK1 );

	if( item == QUICK_ITEM_ADRENALINE )
	{
		EMIT_SOUND( edict(), CHAN_ITEM, "weapons/adrenaline/inject.wav", 0.9f, ATTN_NORM );
		TakeHealth( 35, DMG_GENERIC );
		UTIL_ScreenFade( this, Vector( 45, 105, 255 ), 0.35f, 0.25f, 95, FFADE_IN );
	}
	else
	{
		UTIL_MakeVectors( pev->v_angle );
		const Vector start = GetGunPosition() + gpGlobals->v_forward * 16.0f;
		const Vector velocity = gpGlobals->v_forward * 650.0f + pev->velocity;
		if( item == QUICK_ITEM_GRENADE )
		{
			EMIT_SOUND( edict(), CHAN_ITEM, "weapons/grenade/pinpull.wav", 0.9f, ATTN_NORM );
			CGrenade::ShootTimed( pev, start, velocity, 3.0f );
		}
		else
		{
			CBaseEntity *rat = CBaseEntity::Create( "monster_snark", start,
				pev->v_angle, edict() );
			if( rat )
				rat->pev->velocity = velocity * 0.45f;
		}
	}

	SendQuickItemUpdate( TRUE );
}

void CBasePlayer::UpdateQuickItem( void )
{
	if( m_flQuickItemEnd <= 0.0f || gpGlobals->time < m_flQuickItemEnd )
		return;

	m_flQuickItemEnd = 0.0f;
	pev->viewmodel = m_iszQuickItemRestoreViewmodel;
	pev->weaponmodel = m_iszQuickItemRestoreWeaponmodel;
	SendQuickItemAnimation( this, m_iQuickItemRestoreAnim );
	m_iszQuickItemRestoreViewmodel = 0;
	m_iszQuickItemRestoreWeaponmodel = 0;
}

void CBasePlayer::SendQuickItemUpdate( BOOL force )
{
	if( !gmsgItemSlot )
		return;
	BOOL changed = m_iClientSelectedQuickItem != m_iSelectedQuickItem;
	for( int i = 0; i < QUICK_ITEM_COUNT; ++i )
		changed = changed || m_rgClientQuickItems[i] != m_rgQuickItems[i];
	if( !force && !changed )
		return;

	MESSAGE_BEGIN( MSG_ONE, gmsgItemSlot, NULL, pev );
		WRITE_BYTE( Q_max( 0, Q_min( QUICK_ITEM_COUNT - 1, m_iSelectedQuickItem ) ) );
		for( int i = 0; i < QUICK_ITEM_COUNT; ++i )
			WRITE_BYTE( Q_max( 0, Q_min( 255, m_rgQuickItems[i] ) ) );
	MESSAGE_END();

	m_iClientSelectedQuickItem = m_iSelectedQuickItem;
	for( int i = 0; i < QUICK_ITEM_COUNT; ++i )
		m_rgClientQuickItems[i] = m_rgQuickItems[i];
}
