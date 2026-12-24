/*
swamp.cpp - the giant bug lamp of the mosquito control station (th_buglamp)

Fired by its name it burns, or goes out again. While it burns, mosquitoes within `radius` forget the player and fly to
it, and what comes within `reach` is burnt one at a time. If it has a `target`, the info_target of that name is its foot:
whoever walks within `footreach` of that is struck, too, the player included.
*/
#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "effects.h"
#include "swamp.h"

#define LAMP_BEAM		"sprites/lgtning.spr"
#define LAMP_FLASH		"sprites/muzzleflash1.spr"
#define LAMP_HUM		"swamp/lamp_hum.wav"

static const char *g_zaps[] = { "swamp/zap1.wav", "swamp/zap2.wav", "swamp/zap3.wav" };

class CBugLamp : public CPointEntity
{
public:
	void Spawn( void );
	void Precache( void );
	void KeyValue( KeyValueData *pkvd );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	void EXPORT Burn( void );
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	float	m_flReach, m_flFootReach;
	BOOL	m_fLit;

private:
	void Strike( CBaseEntity *victim, const Vector &from, float damage );

	float	m_flNextZap, m_flNextFoot;
	int	m_iBeam;
};

LINK_ENTITY_TO_CLASS( th_buglamp, CBugLamp )

TYPEDESCRIPTION CBugLamp::m_SaveData[] =
{
	DEFINE_FIELD( CBugLamp, m_flReach, FIELD_FLOAT ),
	DEFINE_FIELD( CBugLamp, m_flFootReach, FIELD_FLOAT ),
	DEFINE_FIELD( CBugLamp, m_fLit, FIELD_BOOLEAN ),
	DEFINE_FIELD( CBugLamp, m_flNextZap, FIELD_TIME ),
	DEFINE_FIELD( CBugLamp, m_flNextFoot, FIELD_TIME ),
};
IMPLEMENT_SAVERESTORE( CBugLamp, CPointEntity )

// the lamp that burnt last. It says so with every think: after a level change or a load an old one is not believed
static struct { EHANDLE lamp; float seen; } g_burning;

BOOL BugLamp_Draws( const Vector &from, int number, Vector &goal )
{
	CBaseEntity *lamp = g_burning.lamp;
	if( !lamp || gpGlobals->time < g_burning.seen || gpGlobals->time > g_burning.seen + 1.0f ) return FALSE;
	if(( lamp->pev->origin - from ).Length() > lamp->pev->armorvalue ) return FALSE;

	// in circles that become narrower
	const float phase = gpGlobals->time * 1.7f + number * 2.4f;
	const float wide = Q_min( 150.0f, ( lamp->pev->origin - from ).Length2D() * 0.5f );
	goal = lamp->pev->origin + Vector( cos( phase ) * wide, sin( phase ) * wide, sin( phase * 0.7f ) * 18.0f );
	return TRUE;
}

void CBugLamp::KeyValue( KeyValueData *pkvd )
{
	pkvd->fHandled = TRUE;
	if( FStrEq( pkvd->szKeyName, "radius" )) pev->armorvalue = atof( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "reach" )) m_flReach = atof( pkvd->szValue );
	else if( FStrEq( pkvd->szKeyName, "footreach" )) m_flFootReach = atof( pkvd->szValue );
	else CPointEntity::KeyValue( pkvd );
}

void CBugLamp::Precache( void )
{
	m_iBeam = PRECACHE_MODEL( LAMP_BEAM );
	PRECACHE_MODEL( LAMP_FLASH );
	PRECACHE_SOUND( LAMP_HUM );
	PRECACHE_SOUND_ARRAY( g_zaps );
}

void CBugLamp::Spawn( void )
{
	Precache();
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->classname = MAKE_STRING( "th_buglamp" );
	if( pev->armorvalue <= 0.0f ) pev->armorvalue = 2500.0f;
	if( m_flReach <= 0.0f ) m_flReach = 90.0f;
	if( m_flFootReach <= 0.0f ) m_flFootReach = 100.0f;
}

void CBugLamp::Use( CBaseEntity *, CBaseEntity *, USE_TYPE useType, float )
{
	if( !ShouldToggle( useType, m_fLit )) return;
	m_fLit = !m_fLit;
	if( m_fLit )
	{
		SetThink( &CBugLamp::Burn );
		pev->nextthink = gpGlobals->time + 0.1f;
		EMIT_SOUND( edict(), CHAN_BODY, LAMP_HUM, 1.0f, 0.5f );
	}
	else
	{
		SetThink( NULL );
		STOP_SOUND( edict(), CHAN_BODY, LAMP_HUM );
	}
}

void CBugLamp::Strike( CBaseEntity *victim, const Vector &from, float damage )
{
	const Vector to = victim->Center();

	MESSAGE_BEGIN( MSG_PVS, SVC_TEMPENTITY, to );
		WRITE_BYTE( TE_BEAMPOINTS );
		WRITE_COORD( from.x ); WRITE_COORD( from.y ); WRITE_COORD( from.z );
		WRITE_COORD( to.x ); WRITE_COORD( to.y ); WRITE_COORD( to.z );
		WRITE_SHORT( m_iBeam );
		WRITE_BYTE( 0 );	// first frame
		WRITE_BYTE( 20 );	// frames a second
		WRITE_BYTE( 3 );	// life, 0.1 s
		WRITE_BYTE( 26 );	// width
		WRITE_BYTE( 70 );	// noise
		WRITE_BYTE( 190 ); WRITE_BYTE( 170 ); WRITE_BYTE( 255 );
		WRITE_BYTE( 255 );	// brightness
		WRITE_BYTE( 30 );	// scroll
	MESSAGE_END();
	MESSAGE_BEGIN( MSG_PVS, SVC_TEMPENTITY, to );
		WRITE_BYTE( TE_DLIGHT );
		WRITE_COORD( to.x ); WRITE_COORD( to.y ); WRITE_COORD( to.z );
		WRITE_BYTE( 24 );	// radius, 10 units
		WRITE_BYTE( 170 ); WRITE_BYTE( 150 ); WRITE_BYTE( 255 );
		WRITE_BYTE( 3 );	// life, 0.1 s
		WRITE_BYTE( 60 );
	MESSAGE_END();
	UTIL_Sparks( to );
	EMIT_SOUND_DYN( victim->edict(), CHAN_ITEM, g_zaps[RANDOM_LONG( 0, ARRAYSIZE( g_zaps ) - 1 )], 1.0f, 0.5f, 0, RANDOM_LONG( 92, 108 ));

	victim->TakeDamage( pev, pev, damage, DMG_SHOCK | DMG_NEVERGIB );
}

void CBugLamp::Burn( void )
{
	pev->nextthink = gpGlobals->time + 0.1f;
	g_burning.lamp = this;
	g_burning.seen = gpGlobals->time;

	if( gpGlobals->time >= m_flNextZap )
	{
		// one after the other: that can be seen and heard
		CBaseEntity *next = NULL;
		while(( next = UTIL_FindEntityInSphere( next, pev->origin, m_flReach )) != NULL )
		{
			if( !next->IsAlive() || !FClassnameIs( next->pev, "monster_th_mosquito" )) continue;
			Strike( next, pev->origin, next->pev->health + 10.0f );
			m_flNextZap = gpGlobals->time + RANDOM_FLOAT( 0.25f, 0.6f );
			break;
		}
	}

	if( !FStringNull( pev->target ) && gpGlobals->time >= m_flNextFoot )
	{
		CBaseEntity *foot = UTIL_FindEntityByTargetname( NULL, STRING( pev->target )), *next = NULL;
		while( foot && ( next = UTIL_FindEntityInSphere( next, foot->pev->origin, m_flFootReach )) != NULL )
		{
			if( !next->IsAlive() || next->pev->takedamage == DAMAGE_NO || !FBitSet( next->pev->flags, FL_CLIENT | FL_MONSTER )) continue;
			Strike( next, foot->pev->origin, next->IsPlayer() ? 15.0f : 60.0f );
			m_flNextFoot = gpGlobals->time + 0.7f;
			break;
		}
	}
}
