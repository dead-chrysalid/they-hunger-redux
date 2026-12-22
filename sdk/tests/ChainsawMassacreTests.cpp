#include "chainsaw_massacre_shared.h"
#include "movement_speed_shared.h"
#include <assert.h>
#include <stdio.h>

int main()
{
	assert( SH_MASSACRE_REV_DELAY < SH_MASSACRE_ACTIVATE_DELAY );
    assert( PLAYER_MASSACRE_SPEED_SCALE > 1.0f && PLAYER_MASSACRE_SPEED_SCALE < PLAYER_SPRINT_SPEED_SCALE );
    assert( PLAYER_SPRINT_SPEED_SCALE - PLAYER_MASSACRE_SPEED_SCALE < PLAYER_MASSACRE_SPEED_SCALE - 1.0f );
    const float start = 100.0f, end = start + SH_MASSACRE_DURATION;
	assert( !SH_MassacreRunning( 0, 0, 0 ) ); // fresh spawn / cancelled / restored
	assert( !SH_MassacreRunning( start, end, start - 0.01f ) );
	assert( SH_MassacreRunning( start, end, start ) );
	assert( !SH_MassacreActive( start, end, start + 29.0f / 60.0f ) );
	assert( SH_MassacreActive( start, end, start + 30.0f / 60.0f ) );
	assert( SH_MassacreActive( start, end, end - 0.001f ) );
	assert( !SH_MassacreActive( start, end, end ) );
	assert( !SH_MassacreRunning( start, end, end + 1 ) );
	assert( SH_MASSACRE_RELOAD_DURATION > SH_MASSACRE_ACTIVATE_DELAY );
	assert( fabsf( SH_MassacreRemaining( start, end, start ) - 1.0f ) < 0.0001f );
	assert( fabsf( SH_MassacreRemaining( start, end, start + 5 ) - 0.5f ) < 0.0001f );
	assert( SH_MassacreRemaining( start, end, end ) == 0 );
	// Incoming damage is multiplied once, independent of its damage flags.
	assert( fabsf( 100.0f * SH_MASSACRE_DAMAGE_SCALE - 20.0f ) < 0.0001f );
	assert( SH_MassacreHeartbeat( 0.12f ) > SH_MassacreHeartbeat( 0.5f ) );
	assert( SH_MassacreHeartbeat( 0.29f ) > SH_MassacreHeartbeat( 0.5f ) );
	for( int tick = 0; tick <= 10000; ++tick )
	{
		const float age = tick * 0.001f;
		const float pulse = SH_MassacreHeartbeat( age );
		assert( pulse >= 0 && pulse <= 1 );
		assert( fabsf( pulse - SH_MassacreHeartbeat( age + 0.8f ) ) < 0.0001f );
	}
	// Low frame rates may skip frame 30; activation is a time threshold, not
	// an equality check that could miss the ability entirely.
	assert( SH_MassacreActive( start, end, start + 0.7f ) );
	puts( "Chainsaw Massacre timing, countdown, damage and heartbeat checks passed." );
	return 0;
}
