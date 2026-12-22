#include "movement_speed_shared.h"
#include <cassert>
#include <cmath>

int main()
{
	assert( SH_CommandSpeedLimit( 147.0f, 0 ) == 147.0f );
	assert( fabs( SH_CommandSpeedLimit( 147.0f, 1 ) - 227.85f ) < 0.001f );
	assert( SH_CommandSpeedLimit( 0.0f, 1 ) == 0.0f ); // no custom limit
	assert( fabs( SH_SprintThreshold( 200.0f, 147.0f ) - 140.0f ) < 0.001f );
	assert( SH_SprintThreshold( 200.0f, 0.0f ) == 200.0f );
	assert( SH_SprintThreshold( 200.0f, 320.0f ) == 200.0f );
	assert( SH_SprintThreshold( -1.0f, 147.0f ) == 0.0f );
	// Sprint command input must reach movement's encumbered sprint cap.
	const float walking = 147.0f;
	const float sprinting = SH_CommandSpeedLimit( walking, 1 );
	assert( sprinting > walking );
	assert( sprinting >= SH_SprintThreshold( 200.0f, walking ) );
	return 0;
}
