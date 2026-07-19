#pragma once

class CBaseEntity;

bool BallisticBulletsEnabled( int iBulletType );
void PrecacheBallisticBulletModels( void );

void SpawnBallisticBullet(
	CBaseEntity *pShooter,
	entvars_t *pevAttacker,
	const Vector &vecSrc,
	const Vector &vecDirection,
	float flDistance,
	int iBulletType,
	float flDamage,
	int bitsDamageType );
