#include "melee_impact_shared.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

int main()
{
	for( const char texture : { CHAR_TEX_METAL, CHAR_TEX_VENT, CHAR_TEX_GRATE } )
	{
		assert( SH_UseMetalMeleeSound( true, texture, false ) );
		assert( !SH_UseMetalMeleeSound( false, texture, false ) );
	}
	assert( SH_UseMetalMeleeSound( true, CHAR_TEX_CONCRETE, true ) );
	assert( !SH_UseMetalMeleeSound( false, CHAR_TEX_CONCRETE, true ) );
	assert( !SH_UseMetalMeleeSound( true, CHAR_TEX_WOOD, false ) );
	assert( !SH_UseMetalMeleeSound( true, CHAR_TEX_FLESH, false ) );
	assert( !SH_UseMetalMeleeSound( true, CHAR_TEX_CONCRETE, false ) );
	assert( strcmp( SH_MELEE_METAL_SOUND, "weapons/valvebat/tomahawk_wall.wav" ) == 0 );
	return 0;
}
