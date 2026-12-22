/***
*
*	Server-authoritative physical bullets and deferred hitscan impacts shared by
*	player and NPC firearms.
*
****/

#include "extdll.h"
#include "util.h"
#include "cbase.h"
#include "weapons.h"
#include "decals.h"
#include "game.h"
#include "ballistic_bullet.h"
#include "dismemberment.h"
#include "../game_shared/ballistic_bullet_shared.h"

#define BALLISTIC_THINK_INTERVAL 0.01f
#define BALLISTIC_MAX_SUBSTEP_TIME 0.02f
#define BALLISTIC_MAX_SUBSTEPS 64
#define BALLISTIC_EDICT_HEADROOM 64
#define DELAYED_HITSCAN_EDICT_HEADROOM 64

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
	bool AdvanceFlight( float flDeltaTime );
	void Impact( CBaseEntity *pOther, TraceResult *pTrace );
	void FinishFlight( void );

	int m_iDamageWeapon;
	EHANDLE m_hShooter;
	EHANDLE m_hAttacker;
	Vector m_vecVelocity;
	float m_flDamage;
	float m_flDistanceRemaining;
	float m_flLastThinkTime;
	int m_iBulletType;
	int m_bitsDamageType;
};

class CDelayedHitscanImpact : public CBaseEntity
{
public:
	void Spawn( void );
	int ObjectCaps( void ) { return ( CBaseEntity::ObjectCaps() & ~FCAP_ACROSS_TRANSITION ) | FCAP_DONT_SAVE; }

	void EXPORT ImpactThink( void );

	static CDelayedHitscanImpact *Create(
		CBaseEntity *pShooter,
		entvars_t *pevAttacker,
		const Vector &vecSrc,
		const Vector &vecEnd,
		const Vector &vecDirection,
		const TraceResult &trace,
		int iBulletType,
		float flDamage,
		int bitsDamageType,
		int iEffects );

private:
	int m_iDamageWeapon;
	EHANDLE m_hShooter;
	EHANDLE m_hAttacker;
	EHANDLE m_hTarget;
	Vector m_vecSrc;
	Vector m_vecEnd;
	Vector m_vecDirection;
	Vector m_vecImpact;
	Vector m_vecPlaneNormal;
	float m_flFraction;
	float m_flPlaneDist;
	float m_flDamage;
	int m_fAllSolid;
	int m_fStartSolid;
	int m_fInOpen;
	int m_fInWater;
	int m_iHitgroup;
	int m_iBulletType;
	int m_bitsDamageType;
	int m_iEffects;
};

LINK_ENTITY_TO_CLASS( ballistic_bullet, CBallisticBullet )
LINK_ENTITY_TO_CLASS( delayed_hitscan_impact, CDelayedHitscanImpact )

void WaterSplash_Line( const Vector &from, const Vector &to, float strength );

bool HitscanImpactDelayEnabled( void )
{
	if( sv_hitscan_impact_delay->value == 0.0f )
		return false;

	return sv_hitscan_impact_delay_min->value > 0.0f || sv_hitscan_impact_delay_max->value > 0.0f;
}

float HitscanImpactDelayForFraction( float flTraceFraction )
{
	const float flConfiguredMin = Q_max( 0.0f, sv_hitscan_impact_delay_min->value );
	const float flConfiguredMax = Q_max( 0.0f, sv_hitscan_impact_delay_max->value );
	const float flMin = Q_min( flConfiguredMin, flConfiguredMax );
	const float flMax = Q_max( flConfiguredMin, flConfiguredMax );
	const float flDistanceFraction = Q_min( 1.0f, Q_max( 0.0f, flTraceFraction ) );

	return flMin + ( flMax - flMin ) * flDistanceFraction;
}

void CDelayedHitscanImpact::Spawn( void )
{
	pev->movetype = MOVETYPE_NONE;
	pev->solid = SOLID_NOT;
	pev->effects |= EF_NODRAW;
	UTIL_SetOrigin( pev, m_vecImpact );

	SetThink( &CDelayedHitscanImpact::ImpactThink );
	pev->nextthink = gpGlobals->time + HitscanImpactDelayForFraction( m_flFraction );
}

CDelayedHitscanImpact *CDelayedHitscanImpact::Create(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	const Vector &vecSrc,
	const Vector &vecEnd,
	const Vector &vecDirection,
	const TraceResult &trace,
	int iBulletType,
	float flDamage,
	int bitsDamageType,
	int iEffects )
{
	CBaseEntity *pTarget = CBaseEntity::Instance( trace.pHit );
	if( !pTarget )
		return NULL;

	CDelayedHitscanImpact *pImpact = GetClassPtr( (CDelayedHitscanImpact *)NULL );
	pImpact->pev->classname = MAKE_STRING( "delayed_hitscan_impact" );
	pImpact->m_hShooter = pShooter;
	pImpact->m_iDamageWeapon = DismembermentDamageWeapon(pevAttacker ? pevAttacker : (pShooter ? pShooter->pev : NULL));
	pImpact->m_hAttacker = CBaseEntity::Instance( pevAttacker );
	pImpact->m_hTarget = pTarget;
	pImpact->m_vecSrc = vecSrc;
	pImpact->m_vecEnd = vecEnd;
	pImpact->m_vecDirection = vecDirection.Normalize();
	pImpact->m_vecImpact = trace.vecEndPos;
	pImpact->m_vecPlaneNormal = trace.vecPlaneNormal;
	pImpact->m_flFraction = trace.flFraction;
	pImpact->m_flPlaneDist = trace.flPlaneDist;
	pImpact->m_flDamage = flDamage;
	pImpact->m_fAllSolid = trace.fAllSolid;
	pImpact->m_fStartSolid = trace.fStartSolid;
	pImpact->m_fInOpen = trace.fInOpen;
	pImpact->m_fInWater = trace.fInWater;
	pImpact->m_iHitgroup = trace.iHitgroup;
	pImpact->m_iBulletType = iBulletType;
	pImpact->m_bitsDamageType = bitsDamageType;
	pImpact->m_iEffects = iEffects;

	if( pShooter )
		pImpact->pev->owner = pShooter->edict();

	pImpact->Spawn();
	return pImpact;
}

void CDelayedHitscanImpact::ImpactThink( void )
{
	DismembermentDamageScope damageWeapon(m_iDamageWeapon);
	CBaseEntity *pTarget = m_hTarget;
	CBaseEntity *pShooter = m_hShooter;
	CBaseEntity *pAttacker = m_hAttacker;

	if( pTarget )
	{
		TraceResult trace;
		trace.fAllSolid = m_fAllSolid;
		trace.fStartSolid = m_fStartSolid;
		trace.fInOpen = m_fInOpen;
		trace.fInWater = m_fInWater;
		trace.flFraction = m_flFraction;
		trace.vecEndPos = m_vecImpact;
		trace.flPlaneDist = m_flPlaneDist;
		trace.vecPlaneNormal = m_vecPlaneNormal;
		trace.pHit = pTarget->edict();
		trace.iHitgroup = m_iHitgroup;

		entvars_t *pevDamageAttacker = pAttacker ? pAttacker->pev : ( pShooter ? pShooter->pev : pev );
		entvars_t *pevInflictor = pShooter ? pShooter->pev : pev;

		ClearMultiDamage();
		gMultiDamage.type = DMG_BULLET | DMG_NEVERGIB;
		pTarget->TraceAttack( pevDamageAttacker, m_flDamage, m_vecDirection, &trace, m_bitsDamageType );

		if( m_iEffects & DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND )
			TEXTURETYPE_PlaySound( &trace, m_vecSrc, m_vecEnd, m_iBulletType );

		if( m_iEffects & DELAYED_HITSCAN_EFFECT_GUNSHOT_DECAL )
			DecalGunshot( &trace, m_iBulletType );
		if( m_iEffects & DELAYED_HITSCAN_EFFECT_TESLA_DECAL )
			DecalTeslaShot( &trace );

		if( ( m_iEffects & DELAYED_HITSCAN_EFFECT_GLASS_DECAL ) && pTarget->pev->rendermode != 0 )
			UTIL_DecalTrace( &trace, DECAL_GLASSBREAK1 + RANDOM_LONG( 0, 2 ) );

		ApplyMultiDamage( pevInflictor, pevDamageAttacker );
		ClearMultiDamage();

		if( m_iEffects & DELAYED_HITSCAN_EFFECT_TESLA_ARC )
			ApplyTeslaChainDamage( pShooter, pevDamageAttacker, pTarget, trace.vecEndPos );
	}

	SetThink( NULL );
	UTIL_Remove( this );
}

bool QueueDelayedHitscanImpact(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	const Vector &vecSrc,
	const Vector &vecEnd,
	const Vector &vecDirection,
	const TraceResult &trace,
	int iBulletType,
	float flDamage,
	int bitsDamageType,
	int iEffects )
{
	if( !HitscanImpactDelayEnabled() || trace.flFraction >= 1.0f )
		return false;

	// Entity allocation is a hard engine error. Preserve enough slots for map
	// logic and fall back to the caller's immediate impact path under pressure.
	if( NUMBER_OF_ENTITIES() >= gpGlobals->maxEntities - DELAYED_HITSCAN_EDICT_HEADROOM )
		return false;

	return CDelayedHitscanImpact::Create(
		pShooter,
		pevAttacker,
		vecSrc,
		vecEnd,
		vecDirection,
		trace,
		iBulletType,
		flDamage,
		bitsDamageType,
		iEffects ) != NULL;
}

static float BallisticBulletSize( void )
{
	return Q_min( 32.0f, Q_max( 0.5f, sv_bullet_size.value ) );
}

static Vector BallisticPlayerAimDirection(
	CBaseEntity *pShooter,
	const Vector &vecSrc,
	const Vector &vecMuzzle,
	const Vector &vecViewDirection,
	float flDistance )
{
	if( !pShooter || !pShooter->IsPlayer() || sv_bullet_aim_mode.value < 1.0f )
		return vecViewDirection;

	const float flMaxDistance = Q_max( 1.0f, flDistance );
	TraceResult trAim;
	UTIL_TraceLine(
		vecSrc,
		vecSrc + vecViewDirection * flMaxDistance,
		dont_ignore_monsters,
		pShooter->edict(),
		&trAim );

	Vector vecAimPoint;
	if( trAim.flFraction < 1.0f )
	{
		// A visible target owns the crosshair. The physical round still starts at
		// the muzzle and can strike nearer cover along that path.
		vecAimPoint = trAim.vecEndPos;
	}
	else
	{
		// With no target under the crosshair, use a predictable sight-zero point
		// instead of leaving the muzzle ray permanently parallel to the view ray.
		const float flZeroDistance = Q_min(
			flMaxDistance,
			Q_max( 64.0f, sv_bullet_zero_distance.value ) );
		vecAimPoint = vecSrc + vecViewDirection * flZeroDistance;
	}

	const Vector vecToAimPoint = vecAimPoint - vecMuzzle;
	if( vecToAimPoint.Length() <= 0.001f || DotProduct( vecToAimPoint, vecViewDirection ) <= 0.0f )
		return vecViewDirection;

	return vecToAimPoint.Normalize();
}

static const char *BallisticBulletModelForType( int iBulletType )
{
	switch( iBulletType )
	{
	case BULLET_PLAYER_BUCKSHOT:
		return BALLISTIC_BULLET_BUCKSHOT_MODEL;

	case BULLET_PLAYER_357:
	case BULLET_MONSTER_12MM:
		return BALLISTIC_BULLET_MODEL;

	default:
		return BALLISTIC_BULLET_SMALL_MODEL;
	}
}

void PrecacheBallisticBulletModels( void )
{
	PRECACHE_MODEL( BALLISTIC_BULLET_MODEL );
	PRECACHE_MODEL( BALLISTIC_BULLET_SMALL_MODEL );
	PRECACHE_MODEL( BALLISTIC_BULLET_BUCKSHOT_MODEL );
}

bool BallisticBulletsEnabled( int iBulletType )
{
	if( sv_physical_bullets->value == 0.0f || sv_bullet_speed.value <= 0.0f )
		return false;

	// Entity allocation is a hard engine error when the edict array is full.
	// Keep a reserve for map logic and let the caller's original hitscan path
	// handle pathological low-speed/high-fire-rate configurations gracefully.
	if( NUMBER_OF_ENTITIES() >= gpGlobals->maxEntities - BALLISTIC_EDICT_HEADROOM )
		return false;

	return iBulletType != BULLET_NONE && iBulletType != BULLET_PLAYER_MELEE;
}

void CBallisticBullet::Precache( void )
{
	PrecacheBallisticBulletModels();
}

void CBallisticBullet::Spawn( void )
{
	Precache();

	// Flight is advanced manually so bullets are not clamped by the engine's
	// sv_maxvelocity limit (2000 units/second by default).
	pev->movetype = MOVETYPE_NONE;
	pev->solid = SOLID_NOT;

	SET_MODEL( edict(), BallisticBulletModelForType( m_iBulletType ) );

	const float flSize = BallisticBulletSize();
	const float flHalfSize = flSize * 0.5f;
	// All three MMOD projectile models have a roughly nine-unit cross-section.
	// Scale that cross-section to the configured visual/collision diameter.
	pev->scale = flSize / 9.0f;
	pev->rendermode = kRenderNormal;
	pev->renderfx = kRenderFxNone;
	pev->renderamt = 255;
	pev->rendercolor = Vector( 255.0f, 255.0f, 255.0f );

	UTIL_SetSize( pev, Vector( -flHalfSize, -flHalfSize, -flHalfSize ), Vector( flHalfSize, flHalfSize, flHalfSize ) );
	UTIL_SetOrigin( pev, pev->origin );

	SetThink( &CBallisticBullet::BulletThink );
	pev->nextthink = gpGlobals->time + BALLISTIC_THINK_INTERVAL;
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
		vecDir = BallisticPlayerAimDirection( pShooter, vecSrc, vecMuzzle, vecDir, flDistance );
	}

	CBallisticBullet *pBullet = GetClassPtr( (CBallisticBullet *)NULL );
	pBullet->pev->classname = MAKE_STRING( "ballistic_bullet" );
	pBullet->m_hShooter = pShooter;
	pBullet->m_iDamageWeapon = DismembermentDamageWeapon(pevAttacker ? pevAttacker : (pShooter ? pShooter->pev : NULL));
	pBullet->m_hAttacker = CBaseEntity::Instance( pevAttacker );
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

void CBallisticBullet::BulletThink( void )
{
	float flTimeRemaining = Q_max( 0.0f, gpGlobals->time - m_flLastThinkTime );
	m_flLastThinkTime = gpGlobals->time;

	// Normally this is one 10 ms step. After a hitch, consume the elapsed time
	// in short swept segments so gravity does not turn one delayed frame into a
	// visibly incorrect chord through the world.
	for( int i = 0; flTimeRemaining > 0.0f; ++i )
	{
		float flStepTime = Q_min( BALLISTIC_MAX_SUBSTEP_TIME, flTimeRemaining );
		if( i == BALLISTIC_MAX_SUBSTEPS - 1 )
			flStepTime = flTimeRemaining;

		flTimeRemaining -= flStepTime;
		if( !AdvanceFlight( flStepTime ) )
			return;
	}

	pev->nextthink = gpGlobals->time + BALLISTIC_THINK_INTERVAL;
}

bool CBallisticBullet::AdvanceFlight( float flDeltaTime )
{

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

	// A single ray can visibly skim through a model even though the configured
	// bullet sprite overlaps it. Approximate a swept sphere with four additional
	// rays around the centre line and keep the earliest contact. The centre ray
	// remains authoritative when contacts are equal, preserving normal hitgroups.
	const float flCollisionRadius = BallisticBulletSize() * 0.5f;
	if( flCollisionRadius > 0.0f && flStepDistance > 0.0f )
	{
		const Vector vecForward = vecStep.Normalize();
		const Vector vecReference = fabs( vecForward.z ) < 0.99f ? Vector( 0.0f, 0.0f, 1.0f ) : Vector( 1.0f, 0.0f, 0.0f );
		const Vector vecRight = CrossProduct( vecForward, vecReference ).Normalize();
		const Vector vecUp = CrossProduct( vecRight, vecForward ).Normalize();
		const Vector vecOffsets[] =
		{
			vecRight * flCollisionRadius,
			vecRight * -flCollisionRadius,
			vecUp * flCollisionRadius,
			vecUp * -flCollisionRadius
		};

		for( int i = 0; i < ARRAYSIZE( vecOffsets ); ++i )
		{
			TraceResult trCandidate;
			UTIL_TraceLine( vecStart + vecOffsets[i], vecEnd + vecOffsets[i], dont_ignore_monsters, pentIgnore, &trCandidate );
			if( trCandidate.flFraction < tr.flFraction )
				tr = trCandidate;
		}
	}

	// entering water on this step: a splash where it goes in
	WaterSplash_Line( vecStart, tr.vecEndPos, 0.3f );

	const float flDistanceTravelled = flStepDistance * tr.flFraction;
	m_flDistanceRemaining -= flDistanceTravelled;
	m_vecVelocity = m_vecVelocity + vecAcceleration * ( flDeltaTime * tr.flFraction );
	pev->velocity = m_vecVelocity.Normalize() * Q_min( m_vecVelocity.Length(), Q_max( 1.0f, CVAR_GET_FLOAT( "sv_maxvelocity" ) ) );
	pev->angles = UTIL_VecToAngles( m_vecVelocity );
	UTIL_SetOrigin( pev, vecStart + ( vecEnd - vecStart ) * tr.flFraction );

	if( tr.flFraction < 1.0f )
	{
		Impact( CBaseEntity::Instance( tr.pHit ), &tr );
		return false;
	}

	if( fReachedMaxDistance || m_flDistanceRemaining <= 0.0f )
	{
		FinishFlight();
		return false;
	}

	return true;
}

void CBallisticBullet::Impact( CBaseEntity *pOther, TraceResult *pTrace )
{
	DismembermentDamageScope damageWeapon(m_iDamageWeapon);
	CBaseEntity *pShooter = m_hShooter;
	CBaseEntity *pAttacker = m_hAttacker;

	Vector vecDir = m_vecVelocity.Normalize();
	entvars_t *pevAttacker = pAttacker ? pAttacker->pev : ( pShooter ? pShooter->pev : pev );
	entvars_t *pevInflictor = pShooter ? pShooter->pev : pev;

	if( pOther && pOther->pev->takedamage )
	{
		ClearMultiDamage();
		// Match the original FireBullets damage accumulator. Besides gib policy,
		// this avoids activating legacy exact-DMG_BULLET knockback code once per
		// independently arriving pellet (notably the zombie movement jitter).
		gMultiDamage.type = DMG_BULLET | DMG_NEVERGIB;
		pOther->TraceAttack( pevAttacker, m_flDamage, vecDir, pTrace, m_bitsDamageType );
		ApplyMultiDamage( pevInflictor, pevAttacker );
		ClearMultiDamage();
		if( m_bitsDamageType & DMG_SHOCK )
			ApplyTeslaChainDamage( pShooter, pevAttacker, pOther, pTrace->vecEndPos );
	}

	TEXTURETYPE_PlaySound( pTrace, pev->origin - vecDir * 16.0f, pev->origin + vecDir * 16.0f, m_iBulletType );
	if( m_bitsDamageType & DMG_SHOCK )
		DecalTeslaShot( pTrace );
	else
		DecalGunshot( pTrace, m_iBulletType );

	FinishFlight();
}

void CBallisticBullet::FinishFlight( void )
{
	SetThink( NULL );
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
