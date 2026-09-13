#pragma once

class CBaseEntity;

enum DelayedHitscanEffect
{
	DELAYED_HITSCAN_EFFECT_NONE = 0,
	DELAYED_HITSCAN_EFFECT_TEXTURE_SOUND = 1 << 0,
	DELAYED_HITSCAN_EFFECT_GUNSHOT_DECAL = 1 << 1,
	DELAYED_HITSCAN_EFFECT_GLASS_DECAL = 1 << 2,
	DELAYED_HITSCAN_EFFECT_TESLA_DECAL = 1 << 3,
	DELAYED_HITSCAN_EFFECT_TESLA_ARC = 1 << 4
};

void ApplyTeslaChainDamage(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	CBaseEntity *pPrimaryTarget,
	const Vector &vecImpact );

bool BallisticBulletsEnabled( int iBulletType );
void PrecacheBallisticBulletModels( void );

bool HitscanImpactDelayEnabled( void );
float HitscanImpactDelayForFraction( float flTraceFraction );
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
	int iEffects );

void SpawnBallisticBullet(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	const Vector &vecSrc,
	const Vector &vecDirection,
	float flDistance,
	int iBulletType,
	float flDamage,
	int bitsDamageType );
