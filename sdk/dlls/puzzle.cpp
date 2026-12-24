/*
puzzle.cpp - parts of small puzzles: something is picked up, goes in somewhere, and then something else works

func_itemslot: a box, a lock, a holder. Used by a player who carries `count` of the key item `item` (item_inventory,
  names in inventory_shared.h) it takes them and fires `target`. Otherwise it shows `message` and fires `failtarget`.
  It is a master as well: whatever has its targetname as `master` (levers, doors, buttons, triggers) works from then on.
func_lever: turns by `turn` (pitch yaw roll, degrees) around its origin with `speed`. Without a `master`, or when that
  allows it, it stays there and fires `target`; `wait` seconds later it goes back, -1 never. Otherwise it falls back with
  a dull click, shows `message` and fires `failtarget`.

Sounds of both: `noise` when it works, `noise1` when it does not, `noise2` when the lever is pulled.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "player.h"
#include "inventory_shared.h"

BOOL CBasePlayer_GiveKeyItem( CBasePlayer *player, int item, int count );

static void Say( string_t message )
{
	if( !message ) return;
	hudtextparms_t p;
	memset( &p, 0, sizeof( p ));
	p.x = -1;
	p.y = 0.6f;		// above the prompt of the thing
	p.r1 = p.g1 = p.b1 = 230;
	p.a1 = 255;
	p.fadeinTime = 0.2f;
	p.fadeoutTime = 0.6f;
	p.holdTime = 2.5f;
	p.channel = 3;
	UTIL_HudMessageAll( p, STRING( message ));
}

static CBasePlayer *WhoUses( CBaseEntity *activator )
{
	return activator && activator->IsPlayer() ? (CBasePlayer *)activator : NULL;
}

static void Default( string_t &sound, const char *file )
{
	if( !sound ) sound = MAKE_STRING( file );
	PRECACHE_SOUND( STRING( sound ));
}

class CItemSlot : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	int ObjectCaps( void ) { return ( CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | FCAP_MASTER | ( m_fFilled ? 0 : FCAP_IMPULSE_USE ); }
	BOOL IsTriggered( CBaseEntity * ) { return m_fFilled; }
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	string_t	m_iszItem, m_iszFailTarget;
	int	m_iCount;
	BOOL	m_fFilled;
	float	m_flNextTry;
};

LINK_ENTITY_TO_CLASS( func_itemslot, CItemSlot )

TYPEDESCRIPTION CItemSlot::m_SaveData[] =
{
	DEFINE_FIELD( CItemSlot, m_iszItem, FIELD_STRING ),
	DEFINE_FIELD( CItemSlot, m_iszFailTarget, FIELD_STRING ),
	DEFINE_FIELD( CItemSlot, m_iCount, FIELD_INTEGER ),
	DEFINE_FIELD( CItemSlot, m_fFilled, FIELD_BOOLEAN ),
	DEFINE_FIELD( CItemSlot, m_flNextTry, FIELD_TIME ),
};
IMPLEMENT_SAVERESTORE( CItemSlot, CBaseEntity )

void CItemSlot::KeyValue( KeyValueData *pkvd )
{
	pkvd->fHandled = TRUE;
	if( FStrEq( pkvd->szKeyName, "item" )) m_iszItem = ALLOC_STRING( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "failtarget" )) m_iszFailTarget = ALLOC_STRING( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "count" )) m_iCount = atoi( pkvd->szValue );
	else CBaseEntity::KeyValue( pkvd );
}

void CItemSlot::Precache( void )
{
	Default( pev->noise, "buttons/latchunlocked1.wav" );
	Default( pev->noise1, "buttons/latchlocked1.wav" );
}

void CItemSlot::Spawn( void )
{
	Precache();
	pev->solid = SOLID_BSP;
	pev->movetype = MOVETYPE_PUSH;
	SET_MODEL( ENT( pev ), STRING( pev->model ));
	if( m_iCount < 1 ) m_iCount = 1;
	if( !InventoryFindByKey( INV_KIND_KEY, STRING( m_iszItem )))
		ALERT( at_error, "func_itemslot: unknown item \"%s\"\n", STRING( m_iszItem ));
}

void CItemSlot::Use( CBaseEntity *pActivator, CBaseEntity *, USE_TYPE, float )
{
	CBasePlayer *player = WhoUses( pActivator );
	if( m_fFilled || !player || gpGlobals->time < m_flNextTry ) return;
	m_flNextTry = gpGlobals->time + 0.6f;

	const int item = InventoryFindByKey( INV_KIND_KEY, STRING( m_iszItem ));
	if( !item || player->InventoryCount( item ) < m_iCount )
	{
		EMIT_SOUND( edict(), CHAN_ITEM, STRING( pev->noise1 ), 0.7f, ATTN_NORM );
		Say( pev->message );
		if( m_iszFailTarget ) FireTargets( STRING( m_iszFailTarget ), player, this, USE_TOGGLE, 0 );
		return;
	}
	CBasePlayer_GiveKeyItem( player, item, -m_iCount );
	m_fFilled = TRUE;
	EMIT_SOUND( edict(), CHAN_ITEM, STRING( pev->noise ), 1.0f, ATTN_NORM );
	SUB_UseTargets( player, USE_TOGGLE, 0 );
}

class CLever : public CBaseToggle
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	int ObjectCaps( void ) { return ( CBaseToggle::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | ( m_toggle_state == TS_AT_BOTTOM ? FCAP_IMPULSE_USE : 0 ); }
	void EXPORT Pulled( void );
	void EXPORT GoBack( void );
	void EXPORT Back( void );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	string_t	m_iszFailTarget;
	Vector	m_vecTurn;
};

LINK_ENTITY_TO_CLASS( func_lever, CLever )

TYPEDESCRIPTION CLever::m_SaveData[] =
{
	DEFINE_FIELD( CLever, m_iszFailTarget, FIELD_STRING ),
	DEFINE_FIELD( CLever, m_vecTurn, FIELD_VECTOR ),
};
IMPLEMENT_SAVERESTORE( CLever, CBaseToggle )

void CLever::KeyValue( KeyValueData *pkvd )
{
	pkvd->fHandled = TRUE;
	if( FStrEq( pkvd->szKeyName, "failtarget" )) m_iszFailTarget = ALLOC_STRING( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "turn" )) UTIL_StringToVector( m_vecTurn, pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "wait" )) m_flWait = atof( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "master" )) m_sMaster = ALLOC_STRING( pkvd->szValue );
	else CBaseToggle::KeyValue( pkvd );
}

void CLever::Precache( void )
{
	Default( pev->noise, "buttons/lever1.wav" );
	Default( pev->noise1, "buttons/latchlocked2.wav" );
	Default( pev->noise2, "buttons/lever5.wav" );
}

void CLever::Spawn( void )
{
	Precache();
	pev->solid = SOLID_NOT;		// small, and nobody should be able to hold it up
	pev->movetype = MOVETYPE_PUSH;
	SET_MODEL( ENT( pev ), STRING( pev->model ));
	if( pev->speed <= 0.0f ) pev->speed = 220.0f;
	if( m_vecTurn == g_vecZero ) m_vecTurn = Vector( 0, 0, -80 );
	m_vecAngle1 = pev->angles;
	m_vecAngle2 = pev->angles + m_vecTurn;
	m_toggle_state = TS_AT_BOTTOM;
}

void CLever::Use( CBaseEntity *pActivator, CBaseEntity *, USE_TYPE, float )
{
	if( m_toggle_state != TS_AT_BOTTOM ) return;
	m_hActivator = pActivator;
	m_toggle_state = TS_GOING_UP;
	EMIT_SOUND( edict(), CHAN_BODY, STRING( pev->noise2 ), 0.8f, ATTN_NORM );
	SetMoveDone( &CLever::Pulled );
	AngularMove( m_vecAngle2, pev->speed );
}

void CLever::Pulled( void )
{
	m_toggle_state = TS_AT_TOP;
	if( IsLockedByMaster( ))
	{
		EMIT_SOUND( edict(), CHAN_ITEM, STRING( pev->noise1 ), 0.8f, ATTN_NORM );
		Say( pev->message );
		if( m_iszFailTarget ) FireTargets( STRING( m_iszFailTarget ), m_hActivator, this, USE_TOGGLE, 0 );
		SetThink( &CLever::GoBack );
		pev->nextthink = pev->ltime + 0.25f;
		return;
	}
	EMIT_SOUND( edict(), CHAN_ITEM, STRING( pev->noise ), 1.0f, ATTN_NORM );
	SUB_UseTargets( m_hActivator, USE_TOGGLE, 0 );
	if( m_flWait >= 0.0f )
	{
		SetThink( &CLever::GoBack );
		pev->nextthink = pev->ltime + Q_max( m_flWait, 0.1f );
	}
}

void CLever::GoBack( void )
{
	m_toggle_state = TS_GOING_DOWN;
	SetMoveDone( &CLever::Back );
	AngularMove( m_vecAngle1, pev->speed * 0.6f );
}

void CLever::Back( void )
{
	m_toggle_state = TS_AT_BOTTOM;
}
