/***
*
*	Copyright (c) 1996-2002, Valve LLC. All rights reserved.
*	
*	This product contains software technology licensed from Id 
*	Software, Inc. ("Id Technology").  Id Technology (c) 1996 Id Software, Inc. 
*	All Rights Reserved.
*
*   Use, distribution, and modification of this source code and/or resulting
*   object code is restricted to non-commercial enhancements to products from
*   Valve LLC.  All other use, distribution, or modification is prohibited
*   without written permission from Valve LLC.
*
****/
/*

===== h_cycler.cpp ========================================================

  The Halflife Cycler Monsters

*/

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "monsters.h"
#include "animation.h"
#include "weapons.h"
#include "player.h"

#define TEMP_FOR_SCREEN_SHOTS	1
#if TEMP_FOR_SCREEN_SHOTS //===================================================

#define TREE_HEARTBEAT_INTERVAL	21.5f

class CCycler : public CBaseMonster
{
public:
	void GenericCyclerSpawn( const char *szModel, Vector vecMin, Vector vecMax );
	virtual int ObjectCaps( void ) { return ( CBaseEntity::ObjectCaps() | FCAP_IMPULSE_USE ); }
	int TakeDamage( entvars_t* pevInflictor, entvars_t* pevAttacker, float flDamage, int bitsDamageType );
	void Spawn( void );
	void Think( void );
	//void Pain( float flDamage );
	void Use ( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );

	// Don't treat as a live target
	virtual BOOL IsAlive( void ) { return FALSE; }
#if SPEAKABLE_TARGETS
	BOOL IsAllowedToSpeak( void ) { return TRUE; }
#endif
	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	int m_animate;
};

TYPEDESCRIPTION	CCycler::m_SaveData[] =
{
	DEFINE_FIELD( CCycler, m_animate, FIELD_INTEGER ),
};

IMPLEMENT_SAVERESTORE( CCycler, CBaseMonster )

//
// we should get rid of all the other cyclers and replace them with this.
//
class CGenericCycler : public CCycler
{
public:
	void Spawn( void )
	{
		GenericCyclerSpawn( STRING( pev->model ), Vector( -16, -16, 0 ), Vector( 16, 16, 72 ) );
	}
};

LINK_ENTITY_TO_CLASS( cycler, CGenericCycler )

class CTreeCycler : public CCycler
{
public:
	CTreeCycler() : m_vecHullMin( g_vecZero ), m_vecHullMax( g_vecZero ), m_flHeartbeatVolume( 0.45f ), m_flHeartbeatAttenuation( 3.0f ), m_flNextHeartbeatTime( 0.0f ), m_fCustomHullMin( FALSE ), m_fCustomHullMax( FALSE ) {}
	// trees_large.mdl's textures are hidden by the renderer, which places a tree there itself
	virtual const char *TreeModel( void ) { return "models/props/vegetation/trees_large.mdl"; }
	virtual Vector DefaultHullMin( void ) { return Vector( -14, -14, 0 ); }
	virtual Vector DefaultHullMax( void ) { return Vector( 14, 14, 80 ); }
	virtual float DefaultHealth( void ) { return 100.0f; }
	virtual BOOL ShouldBleed( void ) { return FALSE; }
	virtual BOOL IsKillableTree( void ) { return FALSE; }
	virtual BOOL HasHeartbeat( void ) { return FALSE; }
	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];
	void Spawn( void );
	void Think( void );
	void KeyValue( KeyValueData *pkvd );
	void TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType );
	int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
	void Killed( entvars_t *pevAttacker, int iGib );
	int DamageDecal( int bitsDamageType );
	void UpdateOnRemove( void );
	int Classify( void ) { return CLASS_ALIEN_PASSIVE; }
	int BloodColor( void ) { return ShouldBleed() ? BLOOD_COLOR_RED : DONT_BLEED; }
	BOOL IsAlive( void ) { return FALSE; }
	void StartHeartbeat( void );
	void StopHeartbeat( void );
	void EmitHeartbeat( int flags );
	void SpawnDeathGibs( void );

	Vector m_vecHullMin;
	Vector m_vecHullMax;
	float m_flHeartbeatVolume;
	float m_flHeartbeatAttenuation;
	float m_flNextHeartbeatTime;
	int m_fCustomHullMin;
	int m_fCustomHullMax;
};

static BOOL IsChainsawDamage( entvars_t *pevAttacker, int bitsDamageType )
{
	if( !( bitsDamageType & DMG_SLASH ) )
		return FALSE;

	if( FNullEnt( pevAttacker ) || !( pevAttacker->flags & FL_CLIENT ) )
		return FALSE;

	CBasePlayer *pPlayer = (CBasePlayer *)CBaseEntity::Instance( pevAttacker );
	return pPlayer && pPlayer->m_pActiveItem && pPlayer->m_pActiveItem->m_iId == WEAPON_CHAINSAW;
}

TYPEDESCRIPTION	CTreeCycler::m_SaveData[] =
{
	DEFINE_FIELD( CTreeCycler, m_vecHullMin, FIELD_VECTOR ),
	DEFINE_FIELD( CTreeCycler, m_vecHullMax, FIELD_VECTOR ),
	DEFINE_FIELD( CTreeCycler, m_flHeartbeatVolume, FIELD_FLOAT ),
	DEFINE_FIELD( CTreeCycler, m_flHeartbeatAttenuation, FIELD_FLOAT ),
	DEFINE_FIELD( CTreeCycler, m_flNextHeartbeatTime, FIELD_TIME ),
	DEFINE_FIELD( CTreeCycler, m_fCustomHullMin, FIELD_INTEGER ),
	DEFINE_FIELD( CTreeCycler, m_fCustomHullMax, FIELD_INTEGER ),
};

int CTreeCycler::Save( CSave &save )
{
	if( !CCycler::Save( save ) )
		return 0;

	return save.WriteFields( "CTreeCycler", this, m_SaveData, ARRAYSIZE( m_SaveData ) );
}

int CTreeCycler::Restore( CRestore &restore )
{
	if( !CCycler::Restore( restore ) )
		return 0;

	if( !restore.ReadFields( "CTreeCycler", this, m_SaveData, ARRAYSIZE( m_SaveData ) ) )
		return 0;

	StartHeartbeat();
	return 1;
}

LINK_ENTITY_TO_CLASS( cycler_tree, CTreeCycler )

class CTreeCyclerLarge : public CTreeCycler
{
public:
	const char *TreeModel( void ) { return "models/props/vegetation/trees_large.mdl"; }
	Vector DefaultHullMin( void ) { return Vector( -20, -20, 0 ); }
	Vector DefaultHullMax( void ) { return Vector( 20, 20, 100 ); }
};

LINK_ENTITY_TO_CLASS( cycler_tree_large, CTreeCyclerLarge )

class CTreeCyclerBleeding : public CTreeCycler
{
public:
	// killable: keeps the game's own model, it isn't one of the renderer's trees
	const char *TreeModel( void ) { return "models/props/vegetation/trees.mdl"; }
	BOOL ShouldBleed( void ) { return TRUE; }
	BOOL IsKillableTree( void ) { return TRUE; }
	BOOL HasHeartbeat( void ) { return TRUE; }
};

LINK_ENTITY_TO_CLASS( cycler_tree_bleeding, CTreeCyclerBleeding )

void CTreeCycler::KeyValue( KeyValueData *pkvd )
{
	if( FStrEq( pkvd->szKeyName, "hull_min" ) || FStrEq( pkvd->szKeyName, "hull_mins" ) )
	{
		UTIL_StringToVector( (float *)&m_vecHullMin, pkvd->szValue );
		m_fCustomHullMin = TRUE;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "hull_max" ) || FStrEq( pkvd->szKeyName, "hull_maxs" ) )
	{
		UTIL_StringToVector( (float *)&m_vecHullMax, pkvd->szValue );
		m_fCustomHullMax = TRUE;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "heartbeat_volume" ) )
	{
		m_flHeartbeatVolume = atof( pkvd->szValue );
		if( m_flHeartbeatVolume > 1.0f )
			m_flHeartbeatVolume *= 0.1f;
		if( m_flHeartbeatVolume < 0.0f )
			m_flHeartbeatVolume = 0.0f;
		if( m_flHeartbeatVolume > 1.0f )
			m_flHeartbeatVolume = 1.0f;
		pkvd->fHandled = TRUE;
	}
	else if( FStrEq( pkvd->szKeyName, "heartbeat_attenuation" ) )
	{
		m_flHeartbeatAttenuation = atof( pkvd->szValue );
		if( m_flHeartbeatAttenuation < 0.0f )
			m_flHeartbeatAttenuation = 0.0f;
		pkvd->fHandled = TRUE;
	}
	else
	{
		CBaseAnimating::KeyValue( pkvd );
	}
}

void CTreeCycler::Spawn( void )
{
	Vector vecMin = m_fCustomHullMin ? m_vecHullMin : DefaultHullMin();
	Vector vecMax = m_fCustomHullMax ? m_vecHullMax : DefaultHullMax();
	const char *szModel = TreeModel();
	const float flHealth = IsKillableTree() && pev->health > 0.0f ? pev->health : DefaultHealth();

	PRECACHE_MODEL( szModel );
	if( IsKillableTree() )
		PRECACHE_SOUND( "tree/tree_scream.wav" );
	if( HasHeartbeat() )
		PRECACHE_SOUND( "tree/tree_heartbeat.wav" );
	SET_MODEL( ENT( pev ), szModel );

	CCycler::Spawn();

	if( IsKillableTree() )
	{
		pev->health = flHealth;
		pev->max_health = flHealth;
	}
	pev->solid = SOLID_BBOX;
	UTIL_SetSize( pev, vecMin, vecMax );
	UTIL_SetOrigin( pev, pev->origin );

	StartHeartbeat();
}

void CTreeCycler::Think( void )
{
	CCycler::Think();

	if( HasHeartbeat() && m_flHeartbeatVolume > 0.0f && gpGlobals->time >= m_flNextHeartbeatTime )
	{
		EmitHeartbeat( 0 );
	}
}

void CTreeCycler::TraceAttack( entvars_t *pevAttacker, float flDamage, Vector vecDir, TraceResult *ptr, int bitsDamageType )
{
	if( ShouldBleed() && ptr && ( bitsDamageType & ( DMG_CLUB | DMG_SLASH ) ) )
	{
		SpawnBlood( ptr->vecEndPos, BLOOD_COLOR_RED, flDamage * 5.0f );
	}

	if( IsKillableTree() && IsChainsawDamage( pevAttacker, bitsDamageType ) )
	{
		AddMultiDamage( pevAttacker, this, flDamage, bitsDamageType );
	}
}

int CTreeCycler::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	if( !IsKillableTree() || !IsChainsawDamage( pevAttacker, bitsDamageType ) )
		return 1;

	pev->health -= flDamage;
	if( pev->health <= 0.0f )
	{
		Killed( pevAttacker, GIB_NEVER );
		return 0;
	}

	return 1;
}

void CTreeCycler::Killed( entvars_t *pevAttacker, int iGib )
{
	pev->takedamage = DAMAGE_NO;
	pev->solid = SOLID_NOT;
	pev->deadflag = DEAD_DEAD;
	StopHeartbeat();
	EMIT_SOUND( ENT( pev ), CHAN_VOICE, "tree/tree_scream.wav", 1.0f, ATTN_NORM );
	SpawnDeathGibs();
	UTIL_Remove( this );
}

void CTreeCycler::UpdateOnRemove( void )
{
	StopHeartbeat();
	CBaseEntity::UpdateOnRemove();
}

void CTreeCycler::StartHeartbeat( void )
{
	if( !HasHeartbeat() || m_flHeartbeatVolume <= 0.0f )
		return;

	EmitHeartbeat( 0 );
}

void CTreeCycler::StopHeartbeat( void )
{
	if( !HasHeartbeat() )
		return;

	UTIL_EmitAmbientSound( ENT( pev ), pev->origin, "tree/tree_heartbeat.wav", 0, 0, SND_STOP, 0 );
	m_flNextHeartbeatTime = 0.0f;
}

void CTreeCycler::EmitHeartbeat( int flags )
{
	UTIL_EmitAmbientSound( ENT( pev ), pev->origin, "tree/tree_heartbeat.wav", m_flHeartbeatVolume, m_flHeartbeatAttenuation, flags, PITCH_NORM );
	m_flNextHeartbeatTime = gpGlobals->time + TREE_HEARTBEAT_INTERVAL;
}

void CTreeCycler::SpawnDeathGibs( void )
{
	if( !ShouldBleed() )
		return;

	pev->health = -120.0f;
	SpawnBlood( Center(), BLOOD_COLOR_RED, 120.0f );
	CGib::SpawnRandomGibs( pev, 18, TRUE );
	CGib::SpawnStickyGibs( pev, Center(), 8 );
}

int CTreeCycler::DamageDecal( int bitsDamageType )
{
	return -1;
}

// Probe droid imported for tech demo compatibility
//
// PROBE DROID
//
class CCyclerProbe : public CCycler
{
public:	
	void Spawn( void );
};

LINK_ENTITY_TO_CLASS( cycler_prdroid, CCyclerProbe )

void CCyclerProbe::Spawn( void )
{
	pev->origin = pev->origin + Vector( 0, 0, 16 );
	GenericCyclerSpawn( "models/prdroid.mdl", Vector( -16, -16, -16 ), Vector( 16, 16, 16 ) );
}

// Cycler member functions
void CCycler::GenericCyclerSpawn( const char *szModel, Vector vecMin, Vector vecMax )
{
	if( !szModel || !*szModel )
	{
		ALERT( at_error, "cycler at %.0f %.0f %0.f missing modelname\n", (double)pev->origin.x, (double)pev->origin.y, (double)pev->origin.z );
		REMOVE_ENTITY( ENT( pev ) );
		return;
	}

	pev->classname = MAKE_STRING( "cycler" );
	PRECACHE_MODEL( szModel );
	SET_MODEL( ENT( pev ), szModel );

	CCycler::Spawn();

	UTIL_SetSize( pev, vecMin, vecMax );
}

void CCycler::Spawn()
{
	InitBoneControllers();
	pev->solid		= SOLID_SLIDEBOX;
	pev->movetype		= MOVETYPE_NONE;
	pev->takedamage		= DAMAGE_YES;
	pev->effects		= 0;
	pev->health		= 80000;// no cycler should die
	pev->yaw_speed		= 5;
	pev->ideal_yaw		= pev->angles.y;
	ChangeYaw( 360 );

	m_flFrameRate		= 75;
	m_flGroundSpeed		= 0;

	pev->nextthink		+= 1.0f;

	ResetSequenceInfo();

	if( pev->sequence != 0 || pev->frame != 0 )
	{
		m_animate = 0;
		pev->framerate = 0;
	}
	else
	{
		m_animate = 1;
	}
}

//
// cycler think
//
void CCycler::Think( void )
{
	pev->nextthink = gpGlobals->time + 0.1f;

	if( m_animate )
	{
		StudioFrameAdvance();
	}
	if( m_fSequenceFinished && !m_fSequenceLoops )
	{
		// ResetSequenceInfo();
		// hack to avoid reloading model every frame
		pev->animtime = gpGlobals->time;
		pev->framerate = 1.0;
		m_fSequenceFinished = FALSE;
		m_flLastEventCheck = gpGlobals->time;
		pev->frame = 0;
		if( !m_animate )
			pev->framerate = 0.0f;	// FIX: don't reset framerate
	}
}

//
// CyclerUse - starts a rotation trend
//
void CCycler::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	m_animate = !m_animate;
	if( m_animate )
		pev->framerate = 1.0f;
	else
		pev->framerate = 0.0f;
}

//
// CyclerPain , changes sequences when shot
//
//void CCycler::Pain( float flDamage )
int CCycler::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	if( m_animate )
	{
		pev->sequence++;

		ResetSequenceInfo();

		if( m_flFrameRate == 0.0f )
		{
			pev->sequence = 0;
			ResetSequenceInfo();
		}
		pev->frame = 0;
	}
	else
	{
		pev->framerate = 1.0f;
		StudioFrameAdvance( 0.1f );
		pev->framerate = 0;
		ALERT( at_console, "sequence: %d, frame %.0f\n", pev->sequence, (double)pev->frame );
	}

	return 0;
}
#endif

class CCyclerSprite : public CBaseEntity
{
public:
	void Spawn( void );
	void Think( void );
	void Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value );
	virtual int ObjectCaps( void ) { return ( CBaseEntity :: ObjectCaps() | FCAP_DONT_SAVE | FCAP_IMPULSE_USE ); }
	virtual int TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType );
	void Animate( float frames );

	virtual int Save( CSave &save );
	virtual int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	inline int ShouldAnimate( void )
	{
		return m_animate && m_maxFrame > 1.0f;
	}

	int m_animate;
	float m_lastTime;
	float m_maxFrame;
};

LINK_ENTITY_TO_CLASS( cycler_sprite, CCyclerSprite )

TYPEDESCRIPTION	CCyclerSprite::m_SaveData[] =
{
	DEFINE_FIELD( CCyclerSprite, m_animate, FIELD_INTEGER ),
	DEFINE_FIELD( CCyclerSprite, m_lastTime, FIELD_TIME ),
	DEFINE_FIELD( CCyclerSprite, m_maxFrame, FIELD_FLOAT ),
};

IMPLEMENT_SAVERESTORE( CCyclerSprite, CBaseEntity )

void CCyclerSprite::Spawn( void )
{
	pev->solid		= SOLID_SLIDEBOX;
	pev->movetype		= MOVETYPE_NONE;
	pev->takedamage		= DAMAGE_YES;
	pev->effects		= 0;

	pev->frame		= 0;
	pev->nextthink		= gpGlobals->time + 0.1f;
	m_animate		= 1;
	m_lastTime		= gpGlobals->time;

	PRECACHE_MODEL( STRING( pev->model ) );
	SET_MODEL( ENT( pev ), STRING( pev->model ) );

	m_maxFrame = (float)MODEL_FRAMES( pev->modelindex ) - 1;
}

void CCyclerSprite::Think( void )
{
	if( ShouldAnimate() )
		Animate( pev->framerate * ( gpGlobals->time - m_lastTime ) );

	pev->nextthink = gpGlobals->time + 0.1f;
	m_lastTime = gpGlobals->time;
}

void CCyclerSprite::Use( CBaseEntity *pActivator, CBaseEntity *pCaller, USE_TYPE useType, float value )
{
	m_animate = !m_animate;
	ALERT( at_console, "Sprite: %s\n", STRING( pev->model ) );
}

int CCyclerSprite::TakeDamage( entvars_t *pevInflictor, entvars_t *pevAttacker, float flDamage, int bitsDamageType )
{
	if( m_maxFrame > 1.0f )
	{
		Animate( 1.0f );
	}
	return 1;
}

void CCyclerSprite::Animate( float frames )
{ 
	pev->frame += frames;
	if( m_maxFrame > 0 )
		pev->frame = fmod( pev->frame, m_maxFrame );
}

class CWeaponCycler : public CBasePlayerWeapon
{
public:
	void Spawn( void );
	int iItemSlot( void ) { return 1; }
	int GetItemInfo(ItemInfo *p) {return 0; }

	void PrimaryAttack( void );
	void SecondaryAttack( void );
	BOOL Deploy( void );
	void Holster( int skiplocal = 0 );
	int m_iszModel;
	int m_iModel;
};

LINK_ENTITY_TO_CLASS( cycler_weapon, CWeaponCycler )

void CWeaponCycler::Spawn()
{
	pev->solid = SOLID_SLIDEBOX;
	pev->movetype = MOVETYPE_NONE;

	PRECACHE_MODEL( STRING( pev->model ) );
	SET_MODEL( ENT( pev ), STRING( pev->model ) );
	m_iszModel = pev->model;
	m_iModel = pev->modelindex;

	UTIL_SetOrigin( pev, pev->origin );
	UTIL_SetSize( pev, Vector( -16, -16, 0 ), Vector( 16, 16, 16 ) );
	SetTouch( &CBasePlayerItem::DefaultTouch );
}

BOOL CWeaponCycler::Deploy()
{
	m_pPlayer->pev->viewmodel = m_iszModel;
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 1.0f;
	SendWeaponAnim( 0 );
	m_iClip = 0;
	return TRUE;
}

void CWeaponCycler::Holster( int skiplocal /* = 0 */ )
{
	m_pPlayer->m_flNextAttack = UTIL_WeaponTimeBase() + 0.5f;
}

void CWeaponCycler::PrimaryAttack()
{
	SendWeaponAnim( pev->sequence );

	m_flNextPrimaryAttack = gpGlobals->time + 0.3f;
}

void CWeaponCycler::SecondaryAttack( void )
{
	float flFrameRate, flGroundSpeed;

	pev->sequence = ( pev->sequence + 1 ) % 8;

	pev->modelindex = m_iModel;
	void *pmodel = GET_MODEL_PTR( ENT( pev ) );
	GetSequenceInfo( pmodel, pev, &flFrameRate, &flGroundSpeed );
	pev->modelindex = 0;

	if( flFrameRate == 0.0f )
	{
		pev->sequence = 0;
	}

	SendWeaponAnim( pev->sequence );

	m_flNextSecondaryAttack = gpGlobals->time + 0.3f;
}

// Flaming Wreakage
class CWreckage : public CBaseMonster
{
	int Save( CSave &save );
	int Restore( CRestore &restore );
	static TYPEDESCRIPTION m_SaveData[];

	void Spawn( void );
	void Precache( void );
	void Think( void );

	int m_flStartTime;
};

TYPEDESCRIPTION	CWreckage::m_SaveData[] =
{
	DEFINE_FIELD( CWreckage, m_flStartTime, FIELD_TIME ),
};

IMPLEMENT_SAVERESTORE( CWreckage, CBaseMonster )

LINK_ENTITY_TO_CLASS( cycler_wreckage, CWreckage )

void CWreckage::Spawn( void )
{
	pev->solid = SOLID_NOT;
	pev->movetype = MOVETYPE_NONE;
	pev->takedamage = 0;
	pev->effects = 0;

	pev->frame = 0;
	pev->nextthink = gpGlobals->time + 0.1f;

	if( pev->model )
	{
		PRECACHE_MODEL( STRING( pev->model ) );
		SET_MODEL( ENT( pev ), STRING( pev->model ) );
	}
	// pev->scale = 5.0;

	m_flStartTime = (int)gpGlobals->time;
}

void CWreckage::Precache()
{
	if( pev->model )
		PRECACHE_MODEL( STRING( pev->model ) );
}

void CWreckage::Think( void )
{
	StudioFrameAdvance();
	pev->nextthink = gpGlobals->time + 0.2f;

	if( pev->dmgtime )
	{
		if( pev->dmgtime < gpGlobals->time )
		{
			UTIL_Remove( this );
			return;
		}
		else if( RANDOM_FLOAT( 0, pev->dmgtime - m_flStartTime ) > pev->dmgtime - gpGlobals->time )
		{
			return;
		}
	}

	Vector VecSrc;

	VecSrc.x = RANDOM_FLOAT( pev->absmin.x, pev->absmax.x );
	VecSrc.y = RANDOM_FLOAT( pev->absmin.y, pev->absmax.y );
	VecSrc.z = RANDOM_FLOAT( pev->absmin.z, pev->absmax.z );

	MESSAGE_BEGIN( MSG_PVS, SVC_TEMPENTITY, VecSrc );
		WRITE_BYTE( TE_SMOKE );
		WRITE_COORD( VecSrc.x );
		WRITE_COORD( VecSrc.y );
		WRITE_COORD( VecSrc.z );
		WRITE_SHORT( g_sModelIndexSmoke );
		WRITE_BYTE( RANDOM_LONG( 0,49 ) + 50 ); // scale * 10
		WRITE_BYTE( RANDOM_LONG( 0, 3 ) + 8  ); // framerate
	MESSAGE_END();
}
