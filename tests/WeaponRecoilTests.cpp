#include "weapon_recoil_shared.h"

#include <cassert>
#include <cstring>

int main()
{
	static const int weaponIds[] =
	{
		WEAPON_GLOCK, WEAPON_PYTHON, WEAPON_AP9, WEAPON_TAURUS,
		WEAPON_MP5, WEAPON_SHOTGUN, WEAPON_SNIPER, WEAPON_TFCSNIPER,
		WEAPON_CROSSBOW, WEAPON_GAUSS, WEAPON_CHAINGUN
	};
	static const char *weaponNames[] =
	{
		"beretta", "deagle", "uzi", "fiveseven", "m4a1", "mossberg",
		"awp", "g3sg1", "scout", "tesla", "m60"
	};

	static_assert( sizeof( weaponIds ) / sizeof( weaponIds[0] ) ==
		sizeof( weaponNames ) / sizeof( weaponNames[0] ), "roster recoil table mismatch" );
	for( unsigned int i = 0; i < sizeof( weaponIds ) / sizeof( weaponIds[0] ); ++i )
	{
		assert( strcmp( WeaponRecoilGetShortName( weaponIds[i] ), weaponNames[i] ) == 0 );
		assert( WeaponRecoilGetTuning( weaponIds[i] ).flags & WEAPON_RECOIL_ENABLED );
		for( unsigned int other = i + 1; other < sizeof( weaponIds ) / sizeof( weaponIds[0] ); ++other )
			assert( strcmp( weaponNames[i], weaponNames[other] ) != 0 );
	}

	return 0;
}
