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
#include "game.h"
#include "shake.h"
#include "studio.h"

extern int gmsgItemPickup;
extern int gmsgGrenadeCook;

namespace
{
float g_flAdrenalineDuration = 2.160f;
float AdrenalineInjectDelay( void );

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
	case QUICK_ITEM_ADRENALINE:
		AdrenalineInjectDelay(); // load duration and inject event from the same MDL
		return g_flAdrenalineDuration;
	case QUICK_ITEM_GRENADE: return 1.633f; // 50 frames at 30 fps
	default: return 0.833f; // 26 frames at 30 fps
	}
}

float AdrenalineInjectDelay( void )
{
	// Read the same event the client plays, so edits to the MDL's FPS or sound
	// frame also move the authoritative heal. Cache only the resulting time.
	static float delay = -1.0f;
	if( delay >= 0.0f ) return delay;
	delay = 23.0f / 25.0f; // fallback for a missing/malformed event table
	int length = 0;
	byte *data = LOAD_FILE_FOR_ME( "models/weapons/view/v_adrenaline.mdl", &length );
	if( !data ) return delay;
	if( length >= (int)sizeof( studiohdr_t ) )
	{
		const studiohdr_t *header = (const studiohdr_t *)data;
		if( header->numseq > 0 && header->seqindex >= 0 &&
			header->seqindex <= length - (int)sizeof( mstudioseqdesc_t ) )
		{
			const mstudioseqdesc_t *sequence = (const mstudioseqdesc_t *)( data + header->seqindex );
			if( sequence->fps > 0.0f && sequence->numframes > 1 )
				g_flAdrenalineDuration = ( sequence->numframes - 1 ) / sequence->fps;
			if( sequence->fps > 0.0f && sequence->eventindex >= 0 &&
				sequence->eventindex <= length && sequence->numevents >= 0 &&
				sequence->numevents <= ( length - sequence->eventindex ) / (int)sizeof( mstudioevent_t ) )
			{
				const mstudioevent_t *events = (const mstudioevent_t *)( data + sequence->eventindex );
				for( int i = 0; i < sequence->numevents; ++i )
				{
					if( events[i].event == 5004 && events[i].frame >= 0 &&
						events[i].frame < sequence->numframes &&
						!strncmp( events[i].options, "weapons/adrenaline/inject.wav", sizeof( events[i].options ) ) )
						delay = events[i].frame / sequence->fps;
				}
			}
		}
	}
	FREE_FILE( data );
	return delay;
}

float QuickItemEffectDelay( int item )
{
	switch( item )
	{
	case QUICK_ITEM_ADRENALINE: return AdrenalineInjectDelay();
	case QUICK_ITEM_GRENADE: return 40.0f / 30.0f;
	case QUICK_ITEM_EVIL_RAT: return 10.0f / 30.0f;
	default: return 0.0f;
	}
}

void ApplyQuickItemEffect( CBasePlayer *player, int item )
{
	if( item == QUICK_ITEM_ADRENALINE )
	{
		player->TakeHealth( 30, DMG_GENERIC );
		float flIntensity = sv_adrenaline_blue_intensity.value;
		if( flIntensity < 0.0f ) flIntensity = 0.0f;
		if( flIntensity > 255.0f ) flIntensity = 255.0f;
		const int intensity = (int)flIntensity;
		UTIL_ScreenFade( player, Vector( 45, 105, 255 ), 0.35f, 0.25f, intensity, FFADE_IN );
		return;
	}

	UTIL_MakeVectors( player->pev->v_angle );
	const Vector start = player->GetGunPosition() + gpGlobals->v_forward * 16.0f;
	const Vector velocity = gpGlobals->v_forward * 650.0f + player->pev->velocity;
	if( item == QUICK_ITEM_GRENADE )
		CGrenade::ShootTimed( player->pev, start, velocity,
			Q_max( 0.0f, player->m_flGrenadeFuseEnd - gpGlobals->time ) );
	else if( item == QUICK_ITEM_EVIL_RAT )
	{
		CBaseEntity *rat = CBaseEntity::Create( "monster_snark", start,
			player->pev->v_angle, player->edict() );
		if( rat )
			rat->pev->velocity = velocity * 0.45f;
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

const char *QuickItemPickupName( int item )
{
	switch( item )
	{
	case QUICK_ITEM_ADRENALINE: return "item_adrenaline";
	case QUICK_ITEM_GRENADE: return "item_grenade";
	case QUICK_ITEM_EVIL_RAT: return "item_evilrat";
	default: return NULL;
	}
}

int NextOwnedQuickItem( CBasePlayer *player, int current )
{
	if( !player )
		return -1;
	for( int offset = 1; offset <= QUICK_ITEM_COUNT; ++offset )
	{
		const int item = ( current + offset + QUICK_ITEM_COUNT ) % QUICK_ITEM_COUNT;
		if( player->m_rgQuickItems[item] > 0 )
			return item;
	}
	return -1;
}
}

class CQuickItemPickup : public CBasePlayerAmmo
{
public:
	void Spawn( void );
	void Precache( void );
	BOOL AddAmmo( CBaseEntity *other );
	int InteractionKind( CBasePlayer *pPlayer );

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
	pev->classname = MAKE_STRING( QuickItemPickupName( ItemType() ) );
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

int CQuickItemPickup::InteractionKind( CBasePlayer *pPlayer )
{
	(void)pPlayer;
	if( pev->effects & EF_NODRAW )
		return INTERACTION_NONE;
	return ItemType() == QUICK_ITEM_ADRENALINE
		? INTERACTION_MEDKIT
		: INTERACTION_ITEM;
}

BOOL CBasePlayer::GiveQuickItem( int item, int count )
{
	if( item < 0 || item >= QUICK_ITEM_COUNT || count <= 0 )
		return FALSE;
	const int oldCount = m_rgQuickItems[item];
	m_rgQuickItems[item] = Q_min( QuickItemLimit( item ), oldCount + count );
	if( m_rgQuickItems[item] == oldCount )
		return FALSE;
	if( m_iSelectedQuickItem < 0 || m_iSelectedQuickItem >= QUICK_ITEM_COUNT ||
		m_rgQuickItems[m_iSelectedQuickItem] <= 0 )
		m_iSelectedQuickItem = item;
	SendQuickItemUpdate( TRUE );
	const char *pickupName = QuickItemPickupName( item );
	if( gmsgItemPickup && pickupName )
	{
		MESSAGE_BEGIN( MSG_ONE, gmsgItemPickup, NULL, pev );
			WRITE_STRING( pickupName );
		MESSAGE_END();
	}
	return TRUE;
}

void CBasePlayer::CycleQuickItem( void )
{
	if( !IsAlive() || m_flQuickItemEnd > 0.0f )
	{
		SendQuickItemUpdate( TRUE );
		return;
	}
	const int nextItem = NextOwnedQuickItem( this, m_iSelectedQuickItem );
	if( nextItem >= 0 )
		m_iSelectedQuickItem = nextItem;
	SendQuickItemUpdate( TRUE );
}

void CBasePlayer::UseSelectedQuickItem( void )
{
	if( m_hHeldBodyPart != NULL ) return;
	if( IsChainsawMassacreRunning() ) return;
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

	if( m_pActiveItem ) m_pActiveItem->PrepareQuickItemUse();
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

	// Effects happen on their authored animation frame, not on Q press.
	m_iQuickItemPendingEffect = item;
	m_flQuickItemEffectTime = gpGlobals->time + QuickItemEffectDelay( item );
	if( item == QUICK_ITEM_GRENADE )
	{
		m_iGrenadeStage = 1;
		m_flQuickItemEffectTime = gpGlobals->time + 1.2f;
		m_flGrenadeFuseEnd = m_flQuickItemEffectTime + 3.0f;
		m_flQuickItemEnd = m_flGrenadeFuseEnd + 0.5f;
		m_flNextAttack = UTIL_WeaponTimeBase() + 4.7f;
		EMIT_SOUND( edict(), CHAN_ITEM, "weapons/grenade/pinpull.wav", 0.9f, ATTN_NORM );
	}

	SendQuickItemUpdate( TRUE );
}

void CBasePlayer::UpdateQuickItem( void )
{
	if( m_iGrenadeStage )
	{
		const float remaining = m_flGrenadeFuseEnd - gpGlobals->time;
		if( !IsAlive() || remaining <= 0.0f )
		{
			CGrenade::ShootTimed( pev, GetGunPosition(), g_vecZero, Q_max( 0.0f, remaining ) );
			m_iGrenadeStage = 0;
			m_flQuickItemEffectTime = 0.0f;
			m_iQuickItemPendingEffect = -1;
			m_flQuickItemEnd = gpGlobals->time;
			m_flNextAttack = UTIL_WeaponTimeBase();
			SendGrenadeCook( 0.0f );
		}
		else if( m_iGrenadeStage == 1 )
		{
			if( gpGlobals->time < m_flQuickItemEffectTime ) return;
			if( m_bQuickItemHeld )
			{
				SendGrenadeCook( remaining );
				return;
			}
			m_iGrenadeStage = 2;
			SendQuickItemAnimation( this, 1 );
			m_flQuickItemEffectTime = gpGlobals->time + 0.1f;
			m_flQuickItemEnd = gpGlobals->time + 11.0f / 30.0f;
			m_flNextAttack = UTIL_WeaponTimeBase() + 11.0f / 30.0f;
			SendGrenadeCook( 0.0f );
		}
	}
	if( m_flQuickItemEffectTime > 0.0f )
	{
		if( !IsAlive() )
		{
			m_flQuickItemEffectTime = 0.0f;
			m_iQuickItemPendingEffect = -1;
		}
		else if( gpGlobals->time >= m_flQuickItemEffectTime )
		{
			const int item = m_iQuickItemPendingEffect;
			m_flQuickItemEffectTime = 0.0f;
			m_iQuickItemPendingEffect = -1;
			ApplyQuickItemEffect( this, item );
			if( item == QUICK_ITEM_GRENADE ) m_iGrenadeStage = 0;
		}
	}

	// A weapon switch may deploy a new viewmodel while the quick-item animation
	// is still running. In that case the new weapon already owns the visual state;
	// discard the cached restore instead of writing the previous weapon over it.
	if( m_flQuickItemEnd > 0.0f )
	{
		const char *quickItemViewModel = QuickItemViewModel( m_iSelectedQuickItem );
		if( !quickItemViewModel || !pev->viewmodel ||
			!FStrEq( STRING( pev->viewmodel ), quickItemViewModel ) )
		{
			m_flQuickItemEnd = 0.0f;
			m_iszQuickItemRestoreViewmodel = 0;
			m_iszQuickItemRestoreWeaponmodel = 0;
			m_iQuickItemRestoreAnim = 0;
		}
	}
	if( m_flQuickItemEnd <= 0.0f )
	{
		if( m_iQuickItemAfterUse >= 0 )
		{
			// a heal from the inventory key ran with the adrenaline selected
			if( m_rgQuickItems[m_iQuickItemAfterUse] > 0 )
				m_iSelectedQuickItem = m_iQuickItemAfterUse;
			m_iQuickItemAfterUse = -1;
			SendQuickItemUpdate( TRUE );
		}
		if( m_iSelectedQuickItem < 0 || m_iSelectedQuickItem >= QUICK_ITEM_COUNT ||
			m_rgQuickItems[m_iSelectedQuickItem] <= 0 )
		{
			m_iSelectedQuickItem = NextOwnedQuickItem( this, m_iSelectedQuickItem );
			SendQuickItemUpdate( TRUE );
		}
		return;
	}
	if( gpGlobals->time < m_flQuickItemEnd )
		return;

	m_flQuickItemEnd = 0.0f;
	pev->viewmodel = m_iszQuickItemRestoreViewmodel;
	pev->weaponmodel = m_iszQuickItemRestoreWeaponmodel;
	SendQuickItemAnimation( this, m_iQuickItemRestoreAnim );
	m_iszQuickItemRestoreViewmodel = 0;
	m_iszQuickItemRestoreWeaponmodel = 0;
	m_iQuickItemRestoreAnim = 0;
	if( m_iSelectedQuickItem < 0 || m_iSelectedQuickItem >= QUICK_ITEM_COUNT ||
		m_rgQuickItems[m_iSelectedQuickItem] <= 0 )
		m_iSelectedQuickItem = NextOwnedQuickItem( this, m_iSelectedQuickItem );
	SendQuickItemUpdate( TRUE );
}

void CBasePlayer::SendGrenadeCook( float remaining )
{
	if( !gmsgGrenadeCook ) return;
	MESSAGE_BEGIN( MSG_ONE, gmsgGrenadeCook, NULL, pev );
		WRITE_SHORT( (int)( Q_max( 0.0f, remaining ) * 1000.0f ) );
	MESSAGE_END();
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
