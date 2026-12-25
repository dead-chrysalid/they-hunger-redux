// @NAME@: something thrown. Written by tools/new_item.py; what it does when it lands is in Land().
// The attack button makes it ready, letting go throws it, further the longer it was held. Each pickup is one
// ("@UPPER@" ammo); the weapon goes away with the last one.

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"
#include "soundent.h"
#include "explode.h"

namespace
{
const char VIEW_MODEL[] = "@VIEW@";
const char WORLD_MODEL[] = "@WORLD@";
const char PLAYER_MODEL[] = "models/weapons/player/p_crowbar.mdl";

const float RELEASE_DELAY = 7.0f / 30.0f; // the frame of the throw where the hand lets go
const float SPEED_MIN = 480.0f, SPEED_MAX = 860.0f, SPEED_TIME = 0.9f; // seconds of holding for the longest throw

// the sequences of the view model (the same as those of v_@LIKE@.mdl), and (frames - 1) / fps of each
enum { ANIM_IDLE = 0, ANIM_FIDGET, ANIM_READY, ANIM_THROW1, ANIM_THROW2, ANIM_THROW3, ANIM_HOLSTER, ANIM_DRAW };
const float g_durations[] = { 2.000f, 2.500f, 0.429f, 0.533f, 0.533f, 0.533f, 0.667f, 0.667f };

enum { STATE_IN_HAND = 0, STATE_READY, STATE_THROWING };
}

//=========================================================
// in the air
//=========================================================
class C@CLASS@Thrown : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );
	virtual int ObjectCaps( void ) { return CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION; }
	void EXPORT Fly( void );
	void EXPORT Hit( CBaseEntity *pOther );
	void Land( const Vector &spot, const Vector &normal, CBaseEntity *hit );
};
LINK_ENTITY_TO_CLASS( @KEY@_thrown, C@CLASS@Thrown )

void C@CLASS@Thrown::Precache( void )
{
	PRECACHE_MODEL( WORLD_MODEL );
}

void C@CLASS@Thrown::Spawn( void )
{
	Precache();
	pev->movetype = MOVETYPE_TOSS;
	pev->solid = SOLID_BBOX;
	pev->gravity = 0.8f;
	SET_MODEL( ENT( pev ), WORLD_MODEL );
	UTIL_SetSize( pev, Vector( -1, -1, -1 ), Vector( 1, 1, 1 ));
	SetTouch( &C@CLASS@Thrown::Hit );
	SetThink( &C@CLASS@Thrown::Fly );
	pev->nextthink = gpGlobals->time + 0.05f;
}

void C@CLASS@Thrown::Fly( void )
{
	pev->nextthink = gpGlobals->time + 0.05f;
	if( !IsInWorld() )
		UTIL_Remove( this );
}

void C@CLASS@Thrown::Hit( CBaseEntity *pOther )
{
	if( pOther->edict() == pev->owner || pOther->pev->solid == SOLID_TRIGGER )
		return;
	if( UTIL_PointContents( pev->origin ) == CONTENTS_SKY )
	{
		UTIL_Remove( this );
		return;
	}
	TraceResult tr;
	const Vector way = pev->velocity.Length() > 1.0f ? pev->velocity.Normalize() : Vector( 0, 0, -1 );
	UTIL_TraceLine( pev->origin - way * 16.0f, pev->origin + way * 48.0f, ignore_monsters, edict(), &tr );
	const BOOL wall = !tr.fStartSolid && tr.flFraction < 1.0f;
	SetTouch( NULL );
	SetThink( NULL );
	pev->solid = SOLID_NOT;
	Land( wall ? tr.vecEndPos : pev->origin, wall ? tr.vecPlaneNormal : Vector( 0, 0, 1 ), pOther );
	UTIL_Remove( this );
}

// What it does. For now it goes off like a small grenade
void C@CLASS@Thrown::Land( const Vector &spot, const Vector &normal, CBaseEntity *hit )
{
	CBaseEntity *thrower = pev->owner ? CBaseEntity::Instance( pev->owner ) : NULL;
	ExplosionCreate( spot + normal * 8.0f, g_vecZero, thrower ? thrower->edict() : NULL, 60, TRUE );
	CSoundEnt::InsertSound( bits_SOUND_COMBAT, spot, 600, 0.5f );
}

//=========================================================
// in the hand
//=========================================================
class C@CLASS@ : public CBasePlayerWeapon
{
public:
	void Spawn( void );
	void Precache( void );
	int iItemSlot( void ) { return 4; }
	int GetItemInfo( ItemInfo *p );
	int AddToPlayer( CBasePlayer *pPlayer );
	BOOL Deploy( void );
	BOOL CanHolster( void ) { return m_iState == STATE_IN_HAND; }
	void Holster( int skiplocal = 0 );
	void ItemPostFrame( void );
	void WeaponIdle( void );
	BOOL UseDecrement( void ) { return FALSE; }

	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

private:
	void Throw( BOOL dropped );
	int m_iState;
	float m_flReady;	// from now on letting go throws
	float m_flSpeed;
	float m_flRelease;
	float m_flThrowEnd;
	BOOL m_fReleased;
};
LINK_ENTITY_TO_CLASS( weapon_@KEY@, C@CLASS@ )

TYPEDESCRIPTION C@CLASS@::m_SaveData[] =
{
	DEFINE_FIELD( C@CLASS@, m_iState, FIELD_INTEGER ),
	DEFINE_FIELD( C@CLASS@, m_flReady, FIELD_TIME ),
	DEFINE_FIELD( C@CLASS@, m_flSpeed, FIELD_FLOAT ),
	DEFINE_FIELD( C@CLASS@, m_flRelease, FIELD_TIME ),
	DEFINE_FIELD( C@CLASS@, m_flThrowEnd, FIELD_TIME ),
	DEFINE_FIELD( C@CLASS@, m_fReleased, FIELD_BOOLEAN ),
};
IMPLEMENT_SAVERESTORE( C@CLASS@, CBasePlayerWeapon )

void C@CLASS@::Spawn( void )
{
	Precache();
	m_iId = WEAPON_@UPPER@;
	m_iState = STATE_IN_HAND;
	SET_MODEL( ENT( pev ), WORLD_MODEL );
	m_iDefaultAmmo = 1;
	FallInit();
}

void C@CLASS@::Precache( void )
{
	PRECACHE_MODEL( VIEW_MODEL );
	PRECACHE_MODEL( WORLD_MODEL );
	PRECACHE_MODEL( PLAYER_MODEL );
	PRECACHE_MODEL( "models/weapons/view/v_arms.mdl" );
	PRECACHE_SOUND( "weapons/cbar_miss1.wav" );
	UTIL_PrecacheOther( "@KEY@_thrown" );
}

int C@CLASS@::GetItemInfo( ItemInfo *p )
{
	p->pszName = "weapon_@KEY@";
	p->pszAmmo1 = "@UPPER@";
	p->iMaxAmmo1 = AMMO_CARRY_LIMIT;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 3;
	p->iPosition = @POSITION@;
	p->iId = m_iId = WEAPON_@UPPER@;
	p->iWeight = 2;
	p->iFlags = ITEM_FLAG_LIMITINWORLD | ITEM_FLAG_EXHAUSTIBLE;
	return 1;
}

int C@CLASS@::AddToPlayer( CBasePlayer *pPlayer )
{
	if( !CBasePlayerWeapon::AddToPlayer( pPlayer ))
		return FALSE;
	MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
		WRITE_BYTE( m_iId );
	MESSAGE_END();
	return TRUE;
}

BOOL C@CLASS@::Deploy( void )
{
	m_iState = STATE_IN_HAND;
	if( !DefaultDeploy( VIEW_MODEL, PLAYER_MODEL, ANIM_DRAW, "crowbar" ))
		return FALSE;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.45f;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + g_durations[ANIM_DRAW];
	return TRUE;
}

void C@CLASS@::Holster( int skiplocal )
{
	m_iState = STATE_IN_HAND;
	if( m_pPlayer )
	{
		ShowInHand( FALSE );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.35f;
		m_pPlayer->pev->viewmodel = 0;
		if( !m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] )
		{
			// that was the last one: drop the weapon
			m_pPlayer->pev->weapons &= ~( 1 << m_iId );
			SetThink( &CBasePlayerItem::DestroyItem );
			pev->nextthink = gpGlobals->time + 0.1f;
		}
	}
}

void C@CLASS@::Throw( BOOL dropped )
{
	// a little upwards when looking level
	Vector aim = m_pPlayer->pev->v_angle;
	aim.x = aim.x < 0 ? -8.0f + aim.x * ( ( 90.0f - 8.0f ) / 90.0f ) : -8.0f + aim.x * ( ( 90.0f + 8.0f ) / 90.0f );
	UTIL_MakeVectors( aim );
	const Vector eye = m_pPlayer->GetGunPosition();
	Vector src = eye + gpGlobals->v_forward * 18.0f + gpGlobals->v_right * 5.0f;
	TraceResult tr;
	UTIL_TraceLine( eye, src, ignore_monsters, m_pPlayer->edict(), &tr );
	if( tr.flFraction < 1.0f )
		src = tr.vecEndPos - gpGlobals->v_forward * 4.0f;

	CBaseEntity *thing = CBaseEntity::Create( "@KEY@_thrown", src, Vector( 0, m_pPlayer->pev->v_angle.y + 90.0f, 0 ), m_pPlayer->edict() );
	if( thing )
	{
		thing->pev->velocity = dropped ? Vector( 0, 0, -20 ) : gpGlobals->v_forward * m_flSpeed + m_pPlayer->pev->velocity * 0.8f;
		thing->pev->avelocity = dropped ? g_vecZero : Vector( RANDOM_FLOAT( -60, 60 ), 0, RANDOM_FLOAT( 420, 640 ));
	}
	m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()]--;
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
}

void C@CLASS@::ItemPostFrame( void )
{
	if( !m_pPlayer )
		return;
	ShowInHand( m_iState != STATE_IN_HAND );
	const float now = UTIL_WeaponTimeBase();

	switch( m_iState )
	{
	case STATE_IN_HAND:
		if(( m_pPlayer->pev->button & IN_ATTACK ) && now >= m_flNextPrimaryAttack && m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] > 0 &&
			!m_pPlayer->m_fWasSprinting && m_pPlayer->pev->waterlevel < 3 )
		{
			m_iState = STATE_READY;
			SendWeaponAnim( ANIM_READY );
			m_flReady = now + g_durations[ANIM_READY];
			m_flTimeWeaponIdle = now + 1000.0f;
			return;
		}
		WeaponIdle();
		return;

	case STATE_READY:
		if( !m_pPlayer->IsAlive() )
		{
			Throw( TRUE );
			m_iState = STATE_THROWING;
			m_fReleased = TRUE;
			m_flThrowEnd = now + 0.6f;
			return;
		}
		if(( m_pPlayer->pev->button & IN_ATTACK ) || now < m_flReady )
			return; // the sequence holds its last frame
		m_flSpeed = SPEED_MIN + ( SPEED_MAX - SPEED_MIN ) * Q_min( 1.0f, ( now - m_flReady ) / SPEED_TIME );
		m_iState = STATE_THROWING;
		m_fReleased = FALSE;
		SendWeaponAnim( RANDOM_LONG( ANIM_THROW1, ANIM_THROW3 ));
		EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, "weapons/cbar_miss1.wav", 0.6f, ATTN_NORM, 0, 80 + RANDOM_LONG( 0, 10 ));
		m_flRelease = now + RELEASE_DELAY;
		m_flThrowEnd = now + g_durations[ANIM_THROW1];
		return;

	case STATE_THROWING:
		if( !m_fReleased && now >= m_flRelease )
		{
			Throw( FALSE );
			m_fReleased = TRUE;
		}
		if( now < m_flThrowEnd )
			return;
		m_iState = STATE_IN_HAND;
		if( m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] > 0 )
		{
			SendWeaponAnim( ANIM_DRAW );
			m_flNextPrimaryAttack = m_flTimeWeaponIdle = now + g_durations[ANIM_DRAW];
		}
		else
			RetireWeapon();
		return;
	}
}

void C@CLASS@::WeaponIdle( void )
{
	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;
	const int anim = RANDOM_FLOAT( 0, 1 ) < 0.2f ? ANIM_FIDGET : ANIM_IDLE;
	SendWeaponAnim( anim );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + g_durations[anim] * ( anim == ANIM_IDLE ? 2.0f : 1.0f );
}
