// Molotov: a bottle of petrol with a rag in its neck. The attack button lights the rag; it is thrown
// when the button is let go, further the longer it was held. The bottle breaks on whatever it hits and
// the petrol burns there (fire.cpp). Each pickup is one bottle ("MOLOTOV" ammo); the weapon goes away
// with the last one. Put out by water: in the hand, and in flight.
//
// The flame on the rag is drawn by the client (sdk/cl_dll/fire_fx.cpp), the liquid that sloshes in the
// bottle by the renderer (engine/ref/gl/gl_liquid.c).

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "weapons.h"
#include "player.h"
#include "gamerules.h"
#include "soundent.h"
#include "fire.h"

#define MOL_VIEW_MODEL "models/weapons/view/v_molotov.mdl"
#define MOL_WORLD_MODEL "models/weapons/world/w_molotov.mdl"
#define MOL_PLAYER_MODEL "models/weapons/player/p_crowbar.mdl" // no third-person bottle yet

#define MOL_RELEASE_DELAY ( 7.0f / 30.0f ) // throw sequence frame where the hand lets go
#define MOL_SPEED_MIN 480.0f
#define MOL_SPEED_MAX 860.0f
#define MOL_SPEED_TIME 0.9f	// seconds of holding for the longest throw
#define MOL_PLACES 24		// how large the puddle is

enum molotov_e
{
	MOL_IDLE = 0, MOL_FIDGET, MOL_LIGHT, MOL_THROW1, MOL_THROW2, MOL_THROW3, MOL_HOLSTER, MOL_DRAW
};

// (frames - 1) / fps of v_molotov.mdl, per sequence
static const float g_MolDurations[] = { 2.000f, 2.500f, 0.429f, 0.533f, 0.533f, 0.533f, 0.667f, 0.667f };

enum { MOL_STATE_READY = 0, MOL_STATE_LIT, MOL_STATE_THROWING };

//=========================================================
// the bottle in the air
//=========================================================
class CMolotovBottle : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );
	virtual int ObjectCaps( void ) { return CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION; }
	void EXPORT Fly( void );
	void EXPORT Break( CBaseEntity *pOther );
	void Shatter( const Vector &spot, const Vector &normal, CBaseEntity *hit );
	int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
};
LINK_ENTITY_TO_CLASS( molotov_bottle, CMolotovBottle )

static int g_molotovGlass;

void CMolotovBottle::Precache( void )
{
	PRECACHE_MODEL( MOL_WORLD_MODEL );
	g_molotovGlass = PRECACHE_MODEL( "models/glassgibs.mdl" );
	PRECACHE_SOUND( "fire/bottle_break1.wav" );
	PRECACHE_SOUND( "fire/bottle_break2.wav" );
	PRECACHE_SOUND( "fire/hiss1.wav" );
}

void CMolotovBottle::Spawn( void )
{
	Precache();
	pev->movetype = MOVETYPE_TOSS;
	pev->solid = SOLID_BBOX;
	pev->takedamage = DAMAGE_YES;	// can be shot out of the air
	pev->health = 1;
	pev->gravity = 0.8f;
	SET_MODEL( ENT( pev ), MOL_WORLD_MODEL );
	UTIL_SetSize( pev, Vector( -1, -1, -1 ), Vector( 1, 1, 1 ));
	pev->body = 1; // lit: the client puts the flame on it
	SetTouch( &CMolotovBottle::Break );
	SetThink( &CMolotovBottle::Fly );
	pev->nextthink = gpGlobals->time + 0.05f;
}

void CMolotovBottle::Fly( void )
{
	pev->nextthink = gpGlobals->time + 0.05f;
	if( !IsInWorld() )
	{
		UTIL_Remove( this );
		return;
	}
	if( pev->body && pev->waterlevel > 0 )
	{
		pev->body = 0;
		EMIT_SOUND( edict(), CHAN_BODY, "fire/hiss1.wav", 0.8f, ATTN_NORM );
	}
}

int CMolotovBottle::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	if( pev->takedamage == DAMAGE_NO )
		return 0;
	Shatter( pev->origin, Vector( 0, 0, 1 ), NULL );
	return 1;
}

void CMolotovBottle::Break( CBaseEntity *pOther )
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
	Vector spot = pev->origin, normal( 0, 0, 1 );
	if( !tr.fStartSolid && tr.flFraction < 1.0f )
	{
		spot = tr.vecEndPos;
		normal = tr.vecPlaneNormal;
	}
	Shatter( spot, normal, pOther );
}

void CMolotovBottle::Shatter( const Vector &spot, const Vector &normal, CBaseEntity *hit )
{
	pev->takedamage = DAMAGE_NO;
	SetTouch( NULL );
	SetThink( NULL );
	pev->solid = SOLID_NOT;
	CBaseEntity *thrower = pev->owner ? CBaseEntity::Instance( pev->owner ) : NULL;
	const BOOL lit = pev->body == 1;

	UTIL_EmitAmbientSound( ENT( 0 ), spot, RANDOM_LONG( 0, 1 ) ? "fire/bottle_break1.wav" : "fire/bottle_break2.wav", 1.0f, ATTN_NORM, 0, RANDOM_LONG( 94, 106 ));
	MESSAGE_BEGIN( MSG_PVS, SVC_TEMPENTITY, spot );
		WRITE_BYTE( TE_BREAKMODEL );
		WRITE_COORD( spot.x ); WRITE_COORD( spot.y ); WRITE_COORD( spot.z );
		WRITE_COORD( 4 ); WRITE_COORD( 4 ); WRITE_COORD( 4 );
		WRITE_COORD( normal.x * 90 ); WRITE_COORD( normal.y * 90 ); WRITE_COORD( normal.z * 90 + 40 );
		WRITE_BYTE( 12 );
		WRITE_SHORT( g_molotovGlass );
		WRITE_BYTE( 9 );
		WRITE_BYTE( 25 );
		WRITE_BYTE( 1 );	// glass
	MESSAGE_END();
	CSoundEnt::InsertSound( bits_SOUND_COMBAT, spot, 600, 0.5f );

	if( hit && ( hit->pev->flags & ( FL_MONSTER | FL_CLIENT )))
	{
		if( thrower )
			hit->TakeDamage( pev, thrower->pev, 8, DMG_CLUB );
		if( lit )
			Fire_BurnEntity( hit, CVAR_GET_FLOAT( "sv_fire_monster_time" ), thrower );
	}
	if( UTIL_PointContents( spot + normal * 2.0f ) != CONTENTS_WATER )
	{
		if( Fire_Spill( spot, normal, MOL_PLACES, lit, thrower ) > 0 && lit )
			Fire_Ignite( spot + normal * 6.0f, 30.0f, thrower );
	}
	UTIL_Remove( this );
}

//=========================================================
// the bottle in the hand
//=========================================================
class CMolotov : public CBasePlayerWeapon
{
public:
	void Spawn( void );
	void Precache( void );
	int iItemSlot( void ) { return 4; }
	int GetItemInfo( ItemInfo *p );
	int AddToPlayer( CBasePlayer *pPlayer );
	BOOL Deploy( void );
	BOOL CanHolster( void ) { return m_iState == MOL_STATE_READY; }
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
	float m_flLitReady;	// the light sequence has finished: letting go throws
	float m_flSpeed;
	float m_flRelease;
	float m_flThrowEnd;
	BOOL m_fReleased;
};
LINK_ENTITY_TO_CLASS( weapon_molotov, CMolotov )

TYPEDESCRIPTION CMolotov::m_SaveData[] =
{
	DEFINE_FIELD( CMolotov, m_iState, FIELD_INTEGER ),
	DEFINE_FIELD( CMolotov, m_flLitReady, FIELD_TIME ),
	DEFINE_FIELD( CMolotov, m_flSpeed, FIELD_FLOAT ),
	DEFINE_FIELD( CMolotov, m_flRelease, FIELD_TIME ),
	DEFINE_FIELD( CMolotov, m_flThrowEnd, FIELD_TIME ),
	DEFINE_FIELD( CMolotov, m_fReleased, FIELD_BOOLEAN ),
};
IMPLEMENT_SAVERESTORE( CMolotov, CBasePlayerWeapon )

void CMolotov::Spawn( void )
{
	Precache();
	m_iId = WEAPON_MOLOTOV;
	m_iState = MOL_STATE_READY;
	SET_MODEL( ENT( pev ), MOL_WORLD_MODEL );
	m_iDefaultAmmo = 1;
	FallInit();
}

void CMolotov::Precache( void )
{
	PRECACHE_MODEL( MOL_VIEW_MODEL );
	PRECACHE_MODEL( MOL_WORLD_MODEL );
	PRECACHE_MODEL( MOL_PLAYER_MODEL );
	PRECACHE_MODEL( "models/weapons/view/v_arms.mdl" );
	PRECACHE_SOUND( "weapons/zippo.wav" );
	PRECACHE_SOUND( "weapons/cbar_miss1.wav" );
	PRECACHE_SOUND( "fire/rag_light.wav" );
	UTIL_PrecacheOther( "molotov_bottle" );
	UTIL_PrecacheOther( "fire_manager" );
}

int CMolotov::GetItemInfo( ItemInfo *p )
{
	p->pszName = "weapon_molotov";
	p->pszAmmo1 = "MOLOTOV";
	p->iMaxAmmo1 = AMMO_CARRY_LIMIT;
	p->pszAmmo2 = NULL;
	p->iMaxAmmo2 = -1;
	p->iMaxClip = WEAPON_NOCLIP;
	p->iSlot = 3;
	p->iPosition = 1;
	p->iId = m_iId = WEAPON_MOLOTOV;
	p->iWeight = 2;
	p->iFlags = ITEM_FLAG_LIMITINWORLD | ITEM_FLAG_EXHAUSTIBLE;
	return 1;
}

int CMolotov::AddToPlayer( CBasePlayer *pPlayer )
{
	if( !CBasePlayerWeapon::AddToPlayer( pPlayer ))
		return FALSE;
	MESSAGE_BEGIN( MSG_ONE, gmsgWeapPickup, NULL, pPlayer->pev );
		WRITE_BYTE( m_iId );
	MESSAGE_END();
	return TRUE;
}

BOOL CMolotov::Deploy( void )
{
	m_iState = MOL_STATE_READY;
	if( !DefaultDeploy( MOL_VIEW_MODEL, MOL_PLAYER_MODEL, MOL_DRAW, "crowbar" ))
		return FALSE;
	m_flNextPrimaryAttack = UTIL_WeaponTimeBase() + 0.45f;
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + g_MolDurations[MOL_DRAW];
	return TRUE;
}

void CMolotov::Holster( int skiplocal )
{
	m_iState = MOL_STATE_READY;
	if( m_pPlayer )
	{
		ShowInHand( FALSE );
		m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.35f;
		m_pPlayer->pev->viewmodel = 0;
		if( !m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] )
		{
			// the last bottle is gone: drop the weapon
			m_pPlayer->pev->weapons &= ~( 1 << WEAPON_MOLOTOV );
			SetThink( &CBasePlayerItem::DestroyItem );
			pev->nextthink = gpGlobals->time + 0.1f;
		}
	}
}

void CMolotov::Throw( BOOL dropped )
{
	// lob it a little: aim higher when looking level, as the dynamite does
	Vector aim = m_pPlayer->pev->v_angle;
	aim.x = aim.x < 0 ? -8.0f + aim.x * ( ( 90.0f - 8.0f ) / 90.0f ) : -8.0f + aim.x * ( ( 90.0f + 8.0f ) / 90.0f );
	UTIL_MakeVectors( aim );
	const Vector eye = m_pPlayer->GetGunPosition();
	Vector src = eye + gpGlobals->v_forward * 18.0f + gpGlobals->v_right * 5.0f;
	TraceResult tr;
	UTIL_TraceLine( eye, src, ignore_monsters, m_pPlayer->edict(), &tr );
	if( tr.flFraction < 1.0f )
		src = tr.vecEndPos - gpGlobals->v_forward * 4.0f;

	CBaseEntity *bottle = CBaseEntity::Create( "molotov_bottle", src, Vector( 0, m_pPlayer->pev->v_angle.y + 90.0f, 0 ), m_pPlayer->edict() );
	if( bottle )
	{
		bottle->pev->velocity = dropped ? Vector( 0, 0, -20 ) : gpGlobals->v_forward * m_flSpeed + m_pPlayer->pev->velocity * 0.8f;
		bottle->pev->avelocity = dropped ? g_vecZero : Vector( RANDOM_FLOAT( -60, 60 ), 0, RANDOM_FLOAT( 420, 640 ));
	}
	m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()]--;
	m_pPlayer->SetAnimation( PLAYER_ATTACK1 );
}

void CMolotov::ItemPostFrame( void )
{
	if( !m_pPlayer )
		return;
	ShowInHand( m_iState != MOL_STATE_READY );
	const float now = UTIL_WeaponTimeBase();
	const int ammo = m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()];

	switch( m_iState )
	{
	case MOL_STATE_READY:
		if(( m_pPlayer->pev->button & IN_ATTACK ) && now >= m_flNextPrimaryAttack && ammo > 0 &&
			!m_pPlayer->m_fWasSprinting && m_pPlayer->pev->waterlevel < 3 )
		{
			m_iState = MOL_STATE_LIT;
			SendWeaponAnim( MOL_LIGHT );
			m_flLitReady = now + g_MolDurations[MOL_LIGHT];
			m_flTimeWeaponIdle = now + 1000.0f;
			return;
		}
		WeaponIdle();
		return;

	case MOL_STATE_LIT:
		if( !m_pPlayer->IsAlive() )
		{
			Throw( TRUE );
			m_iState = MOL_STATE_THROWING;
			m_fReleased = TRUE;
			m_flThrowEnd = now + 0.6f;
			return;
		}
		if( m_pPlayer->pev->waterlevel == 3 )
		{
			// out: it can be lit again above the water
			EMIT_SOUND( m_pPlayer->edict(), CHAN_WEAPON, "fire/hiss1.wav", 0.6f, ATTN_NORM );
			m_iState = MOL_STATE_READY;
			SendWeaponAnim( MOL_IDLE );
			m_flNextPrimaryAttack = m_flTimeWeaponIdle = now + 0.8f;
			return;
		}
		if(( m_pPlayer->pev->button & IN_ATTACK ) || now < m_flLitReady )
			return; // the light sequence holds its last frame
		m_flSpeed = MOL_SPEED_MIN + ( MOL_SPEED_MAX - MOL_SPEED_MIN ) * Q_min( 1.0f, ( now - m_flLitReady ) / MOL_SPEED_TIME );
		m_iState = MOL_STATE_THROWING;
		m_fReleased = FALSE;
		SendWeaponAnim( RANDOM_LONG( MOL_THROW1, MOL_THROW3 ));
		EMIT_SOUND_DYN( m_pPlayer->edict(), CHAN_WEAPON, "weapons/cbar_miss1.wav", 0.6f, ATTN_NORM, 0, 80 + RANDOM_LONG( 0, 10 ));
		m_flRelease = now + MOL_RELEASE_DELAY;
		m_flThrowEnd = now + g_MolDurations[MOL_THROW1];
		return;

	case MOL_STATE_THROWING:
		if( !m_fReleased && now >= m_flRelease )
		{
			Throw( FALSE );
			m_fReleased = TRUE;
		}
		if( now < m_flThrowEnd )
			return;
		m_iState = MOL_STATE_READY;
		if( m_pPlayer->m_rgAmmo[PrimaryAmmoIndex()] > 0 )
		{
			SendWeaponAnim( MOL_DRAW );
			m_flNextPrimaryAttack = now + g_MolDurations[MOL_DRAW];
			m_flTimeWeaponIdle = now + g_MolDurations[MOL_DRAW];
		}
		else
			RetireWeapon(); // that was the last one
		return;
	}
}

void CMolotov::WeaponIdle( void )
{
	if( m_flTimeWeaponIdle > UTIL_WeaponTimeBase() )
		return;
	const int anim = RANDOM_FLOAT( 0, 1 ) < 0.2f ? MOL_FIDGET : MOL_IDLE;
	SendWeaponAnim( anim );
	m_flTimeWeaponIdle = UTIL_WeaponTimeBase() + g_MolDurations[anim] * ( anim == MOL_IDLE ? 2.0f : 1.0f );
}
