/***
*
*	Server-authoritative physical bullets shared by player and NPC firearms.
*
****/

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "effects.h"
#include "weapons.h"
#include "game.h"
#include "ballistic_bullet.h"

#define BALLISTIC_BULLET_SPRITE "sprites/glow01.spr"
#define BALLISTIC_TRAIL_SPRITE "sprites/laserbeam.spr"

#define BALLISTIC_THINK_INTERVAL 0.01f
#define BALLISTIC_TRAIL_LINGER 0.05f

#define BALLISTIC_COLOR_R 255
#define BALLISTIC_COLOR_G 220
#define BALLISTIC_COLOR_B 32

class CBallisticBullet : public CBaseEntity
{
public:
	void Spawn( void );
	void Precache( void );
	int ObjectCaps( void ) { return ( CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | FCAP_DONT_SAVE; }

	void EXPORT BulletThink( void );

	static CBallisticBullet *Create(
		CBaseEntity *pShooter,
		entvars_t *pevAttacker,
		const Vector &vecSrc,
		const Vector &vecDirection,
		float flDistance,
		int iBulletType,
		float flDamage,
		int bitsDamageType );

private:
	void Impact( CBaseEntity *pOther, TraceResult *pTrace );
	void UpdateTrail( void );
	void FinishFlight( void );

	EHANDLE m_hShooter;
	EHANDLE m_hAttacker;
	EHANDLE m_hTrail;
	Vector m_vecSpawnOrigin;
	Vector m_vecVelocity;
	float m_flDamage;
	float m_flDistanceRemaining;
	float m_flLastThinkTime;
	int m_iBulletType;
	int m_bitsDamageType;
};

LINK_ENTITY_TO_CLASS( ballistic_bullet, CBallisticBullet )

static float BallisticBulletSize( void )
{
	return Q_min( 32.0f, Q_max( 0.5f, sv_bullet_size.value ) );
}

static float BallisticTrailLength( void )
{
	return Q_min( 2048.0f, Q_max( 0.0f, sv_bullet_trail_length.value ) );
}

bool BallisticBulletsEnabled( int iBulletType )
{
	if( sv_physical_bullets.value == 0.0f || sv_bullet_speed.value <= 0.0f )
		return false;

	return iBulletType != BULLET_NONE && iBulletType != BULLET_PLAYER_MELEE;
}

void CBallisticBullet::Precache( void )
{
	PRECACHE_MODEL( BALLISTIC_BULLET_SPRITE );
	PRECACHE_MODEL( BALLISTIC_TRAIL_SPRITE );
}

void CBallisticBullet::Spawn( void )
{
	Precache();

	// Flight is advanced manually so bullets are not clamped by the engine's
	// sv_maxvelocity limit (2000 units/second by default).
	pev->movetype = MOVETYPE_NONE;
	pev->solid = SOLID_NOT;

	SET_MODEL( edict(), BALLISTIC_BULLET_SPRITE );

	const float flSize = BallisticBulletSize();
	const float flHalfSize = flSize * 0.5f;
	pev->scale = flSize / 64.0f;
	pev->rendermode = kRenderGlow;
	pev->renderfx = kRenderFxNoDissipation;
	pev->renderamt = 255;
	pev->rendercolor = Vector( BALLISTIC_COLOR_R, BALLISTIC_COLOR_G, BALLISTIC_COLOR_B );

	UTIL_SetSize( pev, Vector( -flHalfSize, -flHalfSize, -flHalfSize ), Vector( flHalfSize, flHalfSize, flHalfSize ) );
	UTIL_SetOrigin( pev, pev->origin );

	SetThink( &CBallisticBullet::BulletThink );
	pev->nextthink = gpGlobals->time + BALLISTIC_THINK_INTERVAL;

	UpdateTrail();
}

CBallisticBullet *CBallisticBullet::Create(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	const Vector &vecSrc,
	const Vector &vecDirection,
	float flDistance,
	int iBulletType,
	float flDamage,
	int bitsDamageType )
{
	Vector vecDir = vecDirection.Normalize();
	if( vecDir.Length() == 0.0f )
		return NULL;

	const float flSpeed = Q_min( 100000.0f, Q_max( 1.0f, sv_bullet_speed.value ) );
	Vector vecMuzzle = vecSrc;

	// Player weapon traces originate at eye height. Match the established tracer
	// offset so the physical round visibly leaves the first-person gun muzzle.
	if( pShooter && pShooter->IsPlayer() )
	{
		Vector vecRequestedMuzzle = vecSrc + vecDir * 16.0f + gpGlobals->v_right * 2.0f + Vector( 0.0f, 0.0f, -4.0f );
		TraceResult trMuzzle;
		UTIL_TraceLine( vecSrc, vecRequestedMuzzle, dont_ignore_monsters, pShooter->edict(), &trMuzzle );
		vecMuzzle = trMuzzle.vecEndPos;
	}

	CBallisticBullet *pBullet = GetClassPtr( (CBallisticBullet *)NULL );
	pBullet->pev->classname = MAKE_STRING( "ballistic_bullet" );
	pBullet->m_hShooter = pShooter;
	pBullet->m_hAttacker = CBaseEntity::Instance( pevAttacker );
	pBullet->m_vecSpawnOrigin = vecMuzzle;
	pBullet->m_vecVelocity = vecDir * flSpeed;
	pBullet->m_flDamage = flDamage;
	pBullet->m_flDistanceRemaining = Q_max( 1.0f, flDistance );
	pBullet->m_flLastThinkTime = gpGlobals->time;
	pBullet->m_iBulletType = iBulletType;
	pBullet->m_bitsDamageType = bitsDamageType;
	pBullet->pev->origin = vecMuzzle;
	pBullet->pev->velocity = vecDir * Q_min( flSpeed, Q_max( 1.0f, CVAR_GET_FLOAT( "sv_maxvelocity" ) ) );
	pBullet->pev->angles = UTIL_VecToAngles( vecDir );

	if( pShooter )
		pBullet->pev->owner = pShooter->edict();

	pBullet->Spawn();
	return pBullet;
}

void CBallisticBullet::UpdateTrail( void )
{
	const float flConfiguredLength = BallisticTrailLength();
	if( flConfiguredLength <= 0.0f )
	{
		CBeam *pOldTrail = (CBeam *)(CBaseEntity *)m_hTrail;
		if( pOldTrail )
			UTIL_Remove( pOldTrail );
		m_hTrail = NULL;
		return;
	}

	CBeam *pTrail = (CBeam *)(CBaseEntity *)m_hTrail;
	if( !pTrail )
	{
		const int iWidth = Q_min( 255, Q_max( 1, (int)( BallisticBulletSize() * 10.0f + 0.5f ) ) );
		pTrail = CBeam::BeamCreate( BALLISTIC_TRAIL_SPRITE, iWidth );
		pTrail->pev->spawnflags |= SF_BEAM_TEMPORARY;
		pTrail->SetColor( BALLISTIC_COLOR_R, BALLISTIC_COLOR_G, BALLISTIC_COLOR_B );
		pTrail->SetBrightness( 255 );
		pTrail->SetNoise( 0 );
		m_hTrail = pTrail;
	}

	Vector vecDir = m_vecVelocity.Normalize();
	float flTrailLength = Q_min( flConfiguredLength, ( pev->origin - m_vecSpawnOrigin ).Length() );
	pTrail->SetStartPos( pev->origin );
	pTrail->SetEndPos( pev->origin - vecDir * flTrailLength );
	pTrail->RelinkBeam();
}

void CBallisticBullet::BulletThink( void )
{
	float flDeltaTime = gpGlobals->time - m_flLastThinkTime;
	m_flLastThinkTime = gpGlobals->time;
	flDeltaTime = Q_min( 0.1f, Q_max( 0.001f, flDeltaTime ) );

	const float flGravityScale = Q_min( 10.0f, Q_max( 0.0f, sv_bullet_gravity.value ) );
	const float flGravity = g_psv_gravity ? g_psv_gravity->value * flGravityScale : 800.0f * flGravityScale;
	const Vector vecAcceleration( 0.0f, 0.0f, -flGravity );
	const Vector vecStart = pev->origin;
	Vector vecEnd = vecStart + m_vecVelocity * flDeltaTime + vecAcceleration * ( 0.5f * flDeltaTime * flDeltaTime );
	Vector vecStep = vecEnd - vecStart;
	float flStepDistance = vecStep.Length();
	bool fReachedMaxDistance = false;

	if( flStepDistance > m_flDistanceRemaining )
	{
		vecEnd = vecStart + vecStep * ( m_flDistanceRemaining / flStepDistance );
		flStepDistance = m_flDistanceRemaining;
		fReachedMaxDistance = true;
	}

	TraceResult tr;
	CBaseEntity *pShooter = m_hShooter;
	edict_t *pentIgnore = pShooter ? pShooter->edict() : edict();
	UTIL_TraceLine( vecStart, vecEnd, dont_ignore_monsters, pentIgnore, &tr );
	m_flDistanceRemaining -= flStepDistance * tr.flFraction;
	m_vecVelocity = m_vecVelocity + vecAcceleration * ( flDeltaTime * tr.flFraction );
	pev->velocity = m_vecVelocity.Normalize() * Q_min( m_vecVelocity.Length(), Q_max( 1.0f, CVAR_GET_FLOAT( "sv_maxvelocity" ) ) );
	pev->angles = UTIL_VecToAngles( m_vecVelocity );
	UTIL_SetOrigin( pev, vecStart + ( vecEnd - vecStart ) * tr.flFraction );
	UpdateTrail();

	if( tr.flFraction < 1.0f )
	{
		Impact( CBaseEntity::Instance( tr.pHit ), &tr );
		return;
	}

	if( fReachedMaxDistance || m_flDistanceRemaining <= 0.0f )
	{
		FinishFlight();
		return;
	}

	pev->nextthink = gpGlobals->time + BALLISTIC_THINK_INTERVAL;
}

void CBallisticBullet::Impact( CBaseEntity *pOther, TraceResult *pTrace )
{
	CBaseEntity *pShooter = m_hShooter;
	CBaseEntity *pAttacker = m_hAttacker;

	Vector vecDir = m_vecVelocity.Normalize();
	entvars_t *pevAttacker = pAttacker ? pAttacker->pev : ( pShooter ? pShooter->pev : pev );
	entvars_t *pevInflictor = pShooter ? pShooter->pev : pev;

	if( pOther && pOther->pev->takedamage )
	{
		ClearMultiDamage();
		pOther->TraceAttack( pevAttacker, m_flDamage, vecDir, pTrace, m_bitsDamageType );
		ApplyMultiDamage( pevInflictor, pevAttacker );
	}

	TEXTURETYPE_PlaySound( pTrace, pev->origin - vecDir * 16.0f, pev->origin + vecDir * 16.0f, m_iBulletType );
	DecalGunshot( pTrace, m_iBulletType );

	FinishFlight();
}

void CBallisticBullet::FinishFlight( void )
{
	SetThink( NULL );
	UpdateTrail();

	CBeam *pTrail = (CBeam *)(CBaseEntity *)m_hTrail;
	if( pTrail )
		pTrail->LiveForTime( BALLISTIC_TRAIL_LINGER );

	m_hTrail = NULL;
	UTIL_Remove( this );
}

void SpawnBallisticBullet(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	const Vector &vecSrc,
	const Vector &vecDirection,
	float flDistance,
	int iBulletType,
	float flDamage,
	int bitsDamageType )
{
	CBallisticBullet::Create( pShooter, pevAttacker, vecSrc, vecDirection, flDistance, iBulletType, flDamage, bitsDamageType );
}
