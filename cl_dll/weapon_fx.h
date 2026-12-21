#pragma once

// First-person and world weapon effects: layered muzzle flashes, muzzle smoke,
// lingering barrel smoke and textured tracers, drawn as camera-facing cards in
// the transparent triangle pass (rasterized by the RT renderer: additive cards
// are self-lit, smoke is lit by the scene).

struct cl_entity_s;

void WeaponFx_Init( void );
void WeaponFx_VidInit( void );
void WeaponFx_Reset( void );

// studio muzzle flash event (5001 / 5011 / 5021 / 5031) on any entity
// returns false when the classic sprite flash should be used instead
bool WeaponFx_MuzzleEvent( const struct cl_entity_s *entity, int attachment, int options );

// hitscan tracer; the local player's tracer starts at the muzzle of the next
// first-person muzzle flash, so it always leaves the barrel the flash came from
void WeaponFx_Tracer( int shooter, const float *start, const float *end );
// bullet smoke trail from start to end; strength 1 for heavy rounds, ~0.4 for pistol / SMG
void WeaponFx_Trail( const float *start, const float *end, float strength );

// a hit on a bleeding monster (ImpactHit message): blood spray and mist, plus the
// wound and the flinch on the model (renderer command r_impact)
void WeaponFx_Impact( int entity, const float *point, const float *dir, int damage, int kind, int bloodColor );
// a splash on the water surface: strength ~0.3 a bullet, 1 a body, 3 an explosion
void WeaponFx_WaterSplash( const float *surface, float strength, bool sound );

void WeaponFx_Draw( void );
