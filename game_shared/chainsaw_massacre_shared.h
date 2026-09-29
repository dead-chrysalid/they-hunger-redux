#pragma once
#include <math.h>

// v_chainsaw reload: 94 frames at 60 fps. Rage starts at authored frame 30.
static const float SH_MASSACRE_REV_DELAY = 26.0f / 60.0f;
static const float SH_MASSACRE_DURATION = 10.0f;
static const float SH_MASSACRE_ACTIVATE_DELAY = 30.0f / 60.0f;
static const float SH_MASSACRE_RELOAD_DURATION = 93.0f / 60.0f;
static const float SH_MASSACRE_DAMAGE_SCALE = 0.20f;
static const float SH_MASSACRE_FADE_IN = 0.35f;
static const float SH_MASSACRE_FADE_OUT = 0.50f;
#define SH_MASSACRE_SOUND "weapons/chainsaw/chainsaw_massacre.wav"

inline bool SH_MassacreRunning( float start, float end, float now )
{
	return end > start && now >= start && now < end;
}

inline bool SH_MassacreActive( float start, float end, float now )
{
	return SH_MassacreRunning( start, end, now ) && now >= start + SH_MASSACRE_ACTIVATE_DELAY;
}

inline float SH_MassacreRemaining( float start, float end, float now )
{
	return SH_MassacreRunning( start, end, now ) ? ( end - now ) / SH_MASSACRE_DURATION : 0.0f;
}

inline float SH_MassacreHeartbeat( float age )
{
	// A quick double beat followed by a longer rest, rather than a sine wave.
	const float phase = fmodf( age, 0.8f );
	const float firstDistance = fabsf( phase - 0.12f );
	const float secondDistance = fabsf( phase - 0.29f );
	const float first = fminf( firstDistance, 0.8f - firstDistance ) / 0.055f;
	const float second = fminf( secondDistance, 0.8f - secondDistance ) / 0.065f;
	return 0.50f + 0.32f * expf( -first * first ) + 0.18f * expf( -second * second );
}
