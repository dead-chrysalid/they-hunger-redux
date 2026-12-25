// Dynamite: a thrown weapon. The attack button lights the fuse with the
// lighter; holding it keeps the lit stick in hand (cooking), letting go throws
// it. The fuse runs from the moment it catches, in hand or in flight, so a stick
// held too long goes off in the hand. Each pickup is one stick ("TNT" ammo);
// the weapon goes away with the last one.
//
// The lit stick carries a flickering light: on the view model while the fuse
// burns, and on the thrown charge (body 1), both drawn by the client (entity.cpp).

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"
#include "soundent.h"

#define TNT_VIEW_MODEL "models/weapons/view/v_tnt.mdl"
#define TNT_WORLD_MODEL "models/weapons/world/w_tnt.mdl"
#define TNT_PLAYER_MODEL "models/weapons/player/p_crowbar.mdl" // no third-person stick yet

#define TNT_FUSE_TIME 4.0f         // seconds from the fuse catching to the blast
#define TNT_IGNITE_DELAY ( 6.0f / 35.0f ) // light sequence frame where the fuse catches (fuse.wav)
#define TNT_RELEASE_DELAY ( 4.0f / 30.0f ) // throw sequence frame where the hand lets go
#define TNT_THROW_SPEED 620.0f

enum tnt_e
{
	TNT_IDLE = 0,
	TNT_FIDGET,
	TNT_LIGHT,
	TNT_THROW1,
	TNT_THROW2,
	TNT_THROW3,
	TNT_HOLSTER,
	TNT_DRAW
};

// (frames - 1) / fps of v_tnt.mdl, per sequence
static const float g_TntDurations[] = { 2.000f, 2.500f, 0.686f, 0.433f, 0.433f, 0.433f, 0.667f, 0.667f };

enum
{
	TNT_STATE_READY = 0,
	TNT_STATE_LIT,      // lighting / held with the fuse burning
	TNT_STATE_THROWING  // throw sequence playing; the stick leaves at m_flRelease
};

class CTNT : public CBasePlayerWeapon
{
public:
	void Spawn( void );
	void Precache( void );
	int iItemSlot( void ) { return 4; }
	int GetItemInfo( ItemInfo *p );
	int AddToPlayer( CBasePlayer *pPlayer );
	BOOL Deploy( void );
	BOOL CanHolster( void );
	void Holster( int skiplocal = 0 );
	void ItemPostFrame( void );
	void WeaponIdle( void );
	BOOL UseDecrement( void ) { return FALSE; }

	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

private:
	void Throw( float fuseLeft, BOOL inHand );
	int m_iState;
	float m_flFuseEnd;   // when the stick explodes
	float m_flLitReady;  // the light sequence has finished: letting go throws
	float m_flRelease;
	float m_flThrowEnd;
	BOOL m_fReleased;
};

LINK_ENTITY_TO_CLASS( weapon_tnt, CTNT )
// map compatibility: every older explosive pickup is a stick of dynamite now
LINK_ENTITY_TO_CLASS( weapon_dynamite, CTNT )
LINK_ENTITY_TO_CLASS( weapon_handgrenade, CTNT )
LINK_ENTITY_TO_CLASS( item_grenade, CTNT )
LINK_ENTITY_TO_CLASS( weapon_satchel, CTNT )
LINK_ENTITY_TO_CLASS( weapon_c4, CTNT )
LINK_ENTITY_TO_CLASS( weapon_tripmine, CTNT )
LINK_ENTITY_TO_CLASS( weapon_rpg, CTNT )
LINK_ENTITY_TO_CLASS( ammo_ARgrenades, CTNT )
LINK_ENTITY_TO_CLASS( ammo_mp5grenades, CTNT )
LINK_ENTITY_TO_CLASS( ammo_rpgclip, CTNT )
LINK_ENTITY_TO_CLASS( ammo_detpack, CTNT )

TYPEDESCRIPTION CTNT::m_SaveData[] =
{
	DEFINE_FIELD( CTNT, m_iState, FIELD_INTEGER ),
	DEFINE_FIELD( CTNT, m_flFuseEnd, FIELD_TIME ),
	DEFINE_FIELD( CTNT, m_flLitReady, FIELD_TIME ),
	DEFINE_FIELD( CTNT, m_flRelease, FIELD_TIME ),
	DEFINE_FIELD( CTNT, m_flThrowEnd, FIELD_TIME ),
	DEFINE_FIELD( CTNT, m_fReleased, FIELD_BOOLEAN ),
};
IMPLEMENT_SAVERESTORE( CTNT, CBasePlayerWeapon )

void CTNT::Spawn( void )
{
	pev->classname = MAKE_STRING( "weapon_tnt" );
	Precache();
	m_iId = WEAPON_TNT;
	m_iState = TNT_STATE_READY;
	SET_MODEL( ENT( pev ), TNT_WORLD_MODEL );
	m_iDefaultAmmo = 1;
	FallInit();
}

void CTNT::Precache( void )
{
	PRECACHE_MODEL( TNT_VIEW_MODEL );
	PRECACHE_MODEL( TNT_WORLD_MODEL );
	PRECACHE_MODEL( TNT_PLAYER_MODEL );
	PRECACHE_MODEL( "models/weapons/view/v_arms.mdl" );
	PRECACHE_SOUND( "weapons/zippo.wav" );
	PRECACHE_SOUND( "weapons/fuse.wav" );
	PRECACHE_SOUND( "weapons/cbar_miss1.wav" );
	UTIL_PrecacheOther( "grenade" );
}

int CTNT::GetItemInfo( ItemInfo *p )
{
	p->pszName = "weapon_tnt";
	p->pszAmmo1 = "TNT";
	p->iMaxAmmo1 = AMMO_CARRY_LIMIT;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 3;
	p->iPosition = 0;
	p->iId = m_iId = WEAPON_TNT;
	p->iWeight = 2;
	p->iFlags = ITEM_FLAG_LIMITINWORLD | ITEM_FLAG_EXHAUSTIBLE;
	return 1;
}

int CTNT::AddToPlayer( CBasePlayer *pPlayer )
{
	if( !CBasePlayerWeapon::AddToPlayer( pPlayer ))
		return FALSE;
	MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
		WRITE_BYTE( m_iId );
	MESSAGE_END();
	return TRUE;
}

BOOL CTNT::Deploy( void )
{
	m_iState = TNT_STATE_READY;
	if( !DefaultDeploy( TNT_VIEW_MODEL, TNT_PLAYER_MODEL, TNT_DRAW, "crowbar" ))
		return FALSE;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.45f;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + g_TntDurations[TNT_DRAW];
	return TRUE;
}

BOOL CTNT::CanHolster( void )
{
	return m_iState == TNT_STATE_READY; // never put a lit stick in the pocket
}

void CTNT::Holster( int skiplocal )
{
	m_iState = TNT_STATE_READY;
	if( m_pPlayer )
	{
		ShowInHand( FALSE );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.35f;
		m_pPlayer->pev->viewmodel = 0;
		if( !m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] )
		{
			// the last stick is gone: drop the weapon
			m_pPlayer->pev->weapons &= ~( 1 << WEAPON_TNT );
			SetThink( &CBasePlayerItem::DestroyItem );
			pev->nextthink = gpGlobals->time + 0.1f;
		}
	}
}

void CTNT::Throw( float fuseLeft, BOOL inHand )
{
	UTIL_MakeVectors( m_pPlayer->pev->v_angle + m_pPlayer->pev->punchangle );
	Vector aim = m_pPlayer->pev->v_angle;
	// lob it a little: aim higher when looking level, as the hand grenade did
	aim.x = aim.x < 0 ? -10.0f + aim.x * ( ( 90.0f - 10.0f ) / 90.0f ) : -10.0f + aim.x * ( ( 90.0f + 10.0f ) / 90.0f );
	UTIL_MakeVectors( aim );
	Vector src = m_pPlayer->GetGunPosition() + gpGlobals->v_forward * 16.0f + gpGlobals->v_right * 4.0f;
	Vector velocity = inHand ? g_vecZero : gpGlobals->v_forward * TNT_THROW_SPEED + m_pPlayer->pev->velocity;
	if( inHand )
		src = m_pPlayer->GetGunPosition();

	CGrenade *charge = CGrenade::ShootTimed( m_pPlayer->pev, src, velocity, Q_max( 0.0f, fuseLeft ));
	if( charge )
	{
		SET_MODEL( ENT( charge->pev ), TNT_WORLD_MODEL );
		UTIL_SetSize( charge->pev, Vector( 0, 0, 0 ), Vector( 0, 0, 0 ));
		charge->pev->body = 1; // lit: the client puts the fuse light on it
		charge->pev->avelocity = Vector( RANDOM_FLOAT( -300, 300 ), RANDOM_FLOAT( 200, 500 ), 0 );
		if( !inHand )
			EMIT_SOUND_DYN( charge->edict(), CHAN_BODY, "weapons/fuse.wav", 0.7f, ATTN_NORM, 0, 92 + RANDOM_LONG( 0, 10 ));
	}
	m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()]--;
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
}

void CTNT::ItemPostFrame( void )
{
	if( !m_pPlayer )
		return;
	ShowInHand( m_iState != TNT_STATE_READY );
	const float now = UTIL_WeaponTimeBase();
	const int ammo = m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()];

	switch( m_iState )
	{
	case TNT_STATE_READY:
		if(( m_pPlayer->pev->button & IN_ATTACK ) && now >= m_flNextPrimaryAttack && ammo > 0 &&
			!m_pPlayer->m_fWasSprinting && m_pPlayer->pev->waterlevel < 3 )
		{
			m_iState = TNT_STATE_LIT;
			SendWeaponAnim( TNT_LIGHT );
			// the light sequence plays the lighter and fuse sounds itself
			m_flLitReady = now + g_TntDurations[TNT_LIGHT];
			m_flFuseEnd = now + TNT_IGNITE_DELAY + TNT_FUSE_TIME;
			m_flTimeWeaponIdle = now + 1000.0f;
			return;
		}
		WeaponIdle();
		return;

	case TNT_STATE_LIT:
		if( !m_pPlayer->IsAlive() || now >= m_flFuseEnd )
		{
			// held too long (or died holding it): it goes off right here
			Throw( 0.0f, TRUE );
			m_iState = TNT_STATE_THROWING;
			m_fReleased = TRUE;
			m_flThrowEnd = now + 0.6f;
			return;
		}
		if( now - ( m_flFuseEnd - TNT_FUSE_TIME ) > 0.0f && fmod( now, 0.5f ) < gpGlobals->frametime )
			CSoundEnt::InsertSound( bits_SOUND_DANGER, m_pPlayer->pev->origin, 200, 0.3f );
		if(( m_pPlayer->pev->button & IN_ATTACK ) || now < m_flLitReady )
			return; // keep cooking (the light sequence holds its last frame)
		m_iState = TNT_STATE_THROWING;
		m_fReleased = FALSE;
		SendWeaponAnim( RANDOM_LONG( TNT_THROW1, TNT_THROW3 ));
		EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, "weapons/cbar_miss1.wav", 0.6f, ATTN_NORM, 0, 80 + RANDOM_LONG( 0, 10 ));
		m_flRelease = now + TNT_RELEASE_DELAY;
		m_flThrowEnd = now + g_TntDurations[TNT_THROW1];
		return;

	case TNT_STATE_THROWING:
		if( !m_fReleased && now >= m_flRelease )
		{
			Throw( m_flFuseEnd - gpGlobals->time, FALSE );
			m_fReleased = TRUE;
		}
		if( now < m_flThrowEnd )
			return;
		m_iState = TNT_STATE_READY;
		if( m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] > 0 )
		{
			SendWeaponAnim( TNT_DRAW );
			m_flNextPrimaryAttack = now + g_TntDurations[TNT_DRAW];
			m_flTimeWeaponIdle = now + g_TntDurations[TNT_DRAW];
		}
		else
		{
			// that was the last one
			RetireWeapon();
		}
		return;
	}
}

void CTNT::WeaponIdle( void )
{
	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;
	const int anim = RANDOM_FLOAT( 0, 1 ) < 0.2f ? TNT_FIDGET : TNT_IDLE;
	SendWeaponAnim( anim );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + g_TntDurations[anim] * ( anim == TNT_IDLE ? 2.0f : 1.0f );
}

// TNT ammo is only ever picked up as the weapon (a second stick adds one).
