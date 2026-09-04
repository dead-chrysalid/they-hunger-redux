#ifndef ROSTER_SCOPE_SHARED_H
#define ROSTER_SCOPE_SHARED_H

struct RosterScopePresentation
{
	bool active;
	float entryFade;
};

// model: 0 non-scope, 1 AWP, 2 G3SG1. Both MDLs have 0.4-second ADS-in.
inline RosterScopePresentation RosterScopeView( int model, int sequence,
	float animationAge, float targetFov, bool aliveFirstPerson, bool wasActive = false )
{
	RosterScopePresentation result = { false, 0.0f };
	if( !model || !aliveFirstPerson ) return result;
	const bool entering = sequence == (model == 1 ? 5 : 4);
	const bool holding = sequence == (model == 1 ? 7 : 6);
	const bool firing = sequence == (model == 1 ? 4 : 3);
	if( !entering && !holding && !firing ) return result;
	// Zoom begins immediately, but the mesh and blackout own the full entry.
	// Animation and FOV arrive separately; once scoped, latch across stale FOV.
	const bool entryFinished = !entering || animationAge >= 0.4f;
	result.active = wasActive || (entryFinished && targetFov > 0.0f && targetFov <= 25.0f);
	if( !result.active && entering )
	{
		float progress = animationAge / 0.4f;
		if( progress < 0.0f ) progress = 0.0f;
		if( progress > 1.0f ) progress = 1.0f;
		result.entryFade = progress * progress * (3.0f - 2.0f * progress);
	}
	else if( !result.active ) result.entryFade = 1.0f;
	return result;
}
#endif
