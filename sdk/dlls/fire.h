#pragma once
// Fire: places that burn, fuel that lies on the ground, monsters that burn. See fire.cpp and docs/fire.md.
class CBaseEntity;
class CBaseMonster;
class CBaseAnimating;

void Fire_RegisterCommands( void );
void Fire_LinkMessages( void );
void Fire_MapStarted( void );
void Fire_Frame( void );
void Fire_Resend( void );	// the player's client begins anew: tell it everything

// Sets everything within the radius on fire that can burn. How many places caught fire.
int Fire_Ignite( const Vector &spot, float radius, CBaseEntity *attacker );
// Fuel splashes over a surface; what is poured on a wall runs down. Lit: it burns within half a second.
int Fire_Spill( const Vector &spot, const Vector &normal, int places, BOOL lit, CBaseEntity *attacker );
void Fire_Extinguish( const Vector &spot, float radius );
void Fire_Blast( const Vector &spot, float radius, CBaseEntity *attacker );	// an explosion

BOOL Fire_CanBurn( CBaseEntity *entity );
void Fire_BurnEntity( CBaseEntity *entity, float seconds, CBaseEntity *attacker );
BOOL Fire_IsBurning( CBaseEntity *entity );
float Fire_Scorch( CBaseEntity *entity );	// 0..1: how black it is
void Fire_CopyScorch( CBaseEntity *from, CBaseEntity *to );	// a limb of a burnt body

// The monster burns: a living one runs about instead of doing what it would do, a dead one comes for the player.
// Called before its AI.
void Fire_MonsterThink( CBaseMonster *monster );
// The burning dead walk slower. Called after the AI, which may have chosen another animation.
void Fire_MonsterPace( CBaseMonster *monster );

// "flammable" of any entity: "1" burns, "0" never does, or the name of a kind (wood, cloth, ...)
BOOL Fire_KeyValue( CBaseEntity *entity, KeyValueData *pkvd );
