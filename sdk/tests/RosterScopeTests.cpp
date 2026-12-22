#include "roster_scope_shared.h"
#include <cassert>
#include <cmath>

int main()
{
	for( int model = 1; model <= 2; ++model )
	{
		const int in = model == 1 ? 5 : 4;
		assert( RosterScopeView( model, in, -1, 0, true ).entryFade == 0 );
		assert( RosterScopeView( model, in, 0, 0, true ).entryFade == 0 );
		assert( fabs( RosterScopeView( model, in, 0.2f, 0, true ).entryFade - 0.5f ) < 0.001f );
		assert( !RosterScopeView( model, in, 0.39f, 0, true ).active );
		// Immediate target FOV must not skip the authored entry or its blackout.
		assert( !RosterScopeView( model, in, 0, 25, true ).active );
		assert( RosterScopeView( model, in, 0, 25, true ).entryFade == 0 );
		assert( !RosterScopeView( model, in, 0.2f, 25, true ).active );
		assert( fabs( RosterScopeView( model, in, 0.2f, 25, true ).entryFade - 0.5f ) < 0.001f );
		assert( !RosterScopeView( model, in, 0.399f, 25, true ).active );
		assert( RosterScopeView( model, in, 0.4f, 0, true ).entryFade == 1 );
		assert( RosterScopeView( model, in, 9, 0, true ).entryFade == 1 );
		assert( RosterScopeView( model, in, 0.4f, 25, true ).active );
		assert( RosterScopeView( model, in, 0.4f, 25, true ).entryFade == 0 );
		// Separate animation/FOV packets must not expose an unmasked frame.
		const int hold = model == 1 ? 7 : 6;
		assert( RosterScopeView( model, hold, 0, 0, true ).entryFade == 1 );
		assert( RosterScopeView( model, hold, 0, 25, true ).active );
		assert( RosterScopeView( model, hold, 0.1f, 0, true, true ).active );
		assert( RosterScopeView( model, hold, 0.1f, 0, true, true ).entryFade == 0 );
		assert( !RosterScopeView( model, in + 1, 0, 25, true, true ).active );
		// ADS-out, reload/draw cancellation, death and third person never black out.
		assert( RosterScopeView( model, in + 1, 0.2f, 0, true ).entryFade == 0 );
		assert( !RosterScopeView( model, in + 1, 0.2f, 0, true ).active );
		assert( RosterScopeView( model, 11, 0.2f, 0, true ).entryFade == 0 );
		assert( !RosterScopeView( model, in, 0.4f, 25, false ).active );
		assert( RosterScopeView( model, in, 0.4f, 0, false ).entryFade == 0 );
	}
	assert( !RosterScopeView( 0, 5, 0.4f, 25, true ).active );
	assert( RosterScopeView( 0, 5, 0.4f, 0, true ).entryFade == 0 );
	return 0;
}
