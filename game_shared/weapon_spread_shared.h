#pragma once

#ifndef WEAPON_NONE
#define WEAPON_NONE 0
#endif
#ifndef WEAPON_GLOCK
#define WEAPON_GLOCK 2
#endif
#ifndef WEAPON_PYTHON
#define WEAPON_PYTHON 3
#endif
#ifndef WEAPON_MP5
#define WEAPON_MP5 4
#endif
#ifndef WEAPON_CROSSBOW
#define WEAPON_CROSSBOW 6
#endif
#ifndef WEAPON_SHOTGUN
#define WEAPON_SHOTGUN 7
#endif
#ifndef WEAPON_AP9
#define WEAPON_AP9 17
#endif
#ifndef WEAPON_SNIPER
#define WEAPON_SNIPER 19
#endif
#ifndef WEAPON_TFCSNIPER
#define WEAPON_TFCSNIPER 20
#endif
#ifndef WEAPON_TAURUS
#define WEAPON_TAURUS 21
#endif
#ifndef WEAPON_CHAINGUN
#define WEAPON_CHAINGUN 22
#endif
#ifndef WEAPON_GAUSS
#define WEAPON_GAUSS 9
#endif

enum WeaponSpreadFlags
{
	WEAPON_SPREAD_DYNAMIC_CROSSHAIR = 1 << 0
};

struct WeaponSpreadStateModifier
{
	float minSpreadAdd;
	float maxSpreadAdd;
	float focusRateAdd;
	float shotSpreadAddAdd;
};

struct WeaponSpreadTuning
{
	float minSpread;
	float maxSpread;
	float focusRate;
	float shotSpreadAdd;
	float sprintMaxSpreadAddFraction;
	WeaponSpreadStateModifier ads;
	int flags;
};

inline WeaponSpreadStateModifier WeaponSpreadMakeModifier( float flMinSpreadAdd, float flMaxSpreadAdd, float flFocusRateAdd, float flShotSpreadAddAdd )
{
	WeaponSpreadStateModifier modifier;
	modifier.minSpreadAdd = flMinSpreadAdd;
	modifier.maxSpreadAdd = flMaxSpreadAdd;
	modifier.focusRateAdd = flFocusRateAdd;
	modifier.shotSpreadAddAdd = flShotSpreadAddAdd;
	return modifier;
}

inline WeaponSpreadTuning WeaponSpreadMakeTuning( float flMinSpread, float flMaxSpread, float flFocusRate, float flShotSpreadAdd,
	float flSprintMaxSpreadAddFraction, const WeaponSpreadStateModifier& adsModifier, int iFlags )
{
	WeaponSpreadTuning tuning;
	tuning.minSpread = flMinSpread;
	tuning.maxSpread = flMaxSpread;
	tuning.focusRate = flFocusRate;
	tuning.shotSpreadAdd = flShotSpreadAdd;
	tuning.sprintMaxSpreadAddFraction = flSprintMaxSpreadAddFraction;
	tuning.ads = adsModifier;
	tuning.flags = iFlags;
	return tuning;
}

inline float WeaponSpreadMax( float a, float b )
{
	return ( a > b ) ? a : b;
}

inline float WeaponSpreadClamp( float value, float minValue, float maxValue )
{
	if( value < minValue )
		return minValue;
	if( value > maxValue )
		return maxValue;
	return value;
}

inline const char *WeaponSpreadGetShortName( int iWeaponId )
{
	switch( iWeaponId )
	{
	case WEAPON_GLOCK:
		return "beretta";
	case WEAPON_PYTHON:
		return "deagle";
	case WEAPON_MP5:
		return "m4a1";
	case WEAPON_CROSSBOW:
		return "scout";
	case WEAPON_SHOTGUN:
		return "mossberg";
	case WEAPON_GAUSS:
		return "tesla";
	case WEAPON_AP9:
		return "uzi";
	case WEAPON_SNIPER:
		return "awp";
	case WEAPON_TFCSNIPER:
		return "g3sg1";
	case WEAPON_TAURUS:
		return "fiveseven";
	case WEAPON_CHAINGUN:
		return "m60";
	default:
		return "";
	}
}

inline WeaponSpreadTuning WeaponSpreadGetTuning( int iWeaponId )
{
	const WeaponSpreadStateModifier noModifier = WeaponSpreadMakeModifier( 0.0f, 0.0f, 0.0f, 0.0f );
	const bool isRosterFirearm = iWeaponId == WEAPON_GLOCK || iWeaponId == WEAPON_PYTHON ||
		iWeaponId == WEAPON_MP5 || iWeaponId == WEAPON_CROSSBOW || iWeaponId == WEAPON_SHOTGUN ||
		iWeaponId == WEAPON_GAUSS || iWeaponId == WEAPON_AP9 || iWeaponId == WEAPON_SNIPER ||
		iWeaponId == WEAPON_TFCSNIPER || iWeaponId == WEAPON_TAURUS || iWeaponId == WEAPON_CHAINGUN;
	if( isRosterFirearm )
	{
		// Foundation pass: no movement, ADS, recovery, or shot-growth modifiers.
		// Every firearm starts from the same stable, semi-accurate baseline.
		return WeaponSpreadMakeTuning( 0.014f, 0.014f, 0.0f, 0.0f, 0.0f,
			noModifier, WEAPON_SPREAD_DYNAMIC_CROSSHAIR );
	}
	return WeaponSpreadMakeTuning( 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, noModifier, 0 );
}

inline float WeaponSpreadGetEffectiveMin( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flMinSpread = tuning.minSpread;

	if( bInADS )
		flMinSpread += tuning.ads.minSpreadAdd;

	return WeaponSpreadMax( flMinSpread, 0.0f );
}

inline float WeaponSpreadGetEffectiveMax( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flMinSpread = WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting );
	float flMaxSpread = tuning.maxSpread;

	if( bInADS )
		flMaxSpread += tuning.ads.maxSpreadAdd;

	if( bSprinting )
		flMaxSpread += tuning.maxSpread * tuning.sprintMaxSpreadAddFraction;

	return WeaponSpreadMax( flMaxSpread, flMinSpread );
}

inline float WeaponSpreadGetEffectiveFocusRate( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flFocusRate = tuning.focusRate;

	if( bInADS )
		flFocusRate += tuning.ads.focusRateAdd;

	return WeaponSpreadMax( flFocusRate, 0.0f );
}

inline float WeaponSpreadGetEffectiveShotSpreadAdd( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	float flShotSpreadAdd = tuning.shotSpreadAdd;

	if( bInADS )
		flShotSpreadAdd += tuning.ads.shotSpreadAddAdd;

	return WeaponSpreadMax( flShotSpreadAdd, 0.0f );
}

inline float WeaponSpreadGetBaseMinForState( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	return WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting );
}

inline float WeaponSpreadRecoverBase( float flBaseSpread, float flDeltaTime, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flBaseMinSpread = WeaponSpreadGetBaseMinForState( tuning, bInADS, bSprinting );

	if( flDeltaTime > 0.0f )
	{
		const float flFocusAmount = WeaponSpreadGetEffectiveFocusRate( tuning, bInADS, bSprinting ) * flDeltaTime;

		if( bSprinting )
		{
			const float flBaseMaxSpread = WeaponSpreadGetEffectiveMax( tuning, bInADS, bSprinting );

			if( flBaseSpread < flBaseMaxSpread )
				flBaseSpread = WeaponSpreadClamp( flBaseSpread + flFocusAmount, flBaseMinSpread, flBaseMaxSpread );
		}
		else
		{
			flBaseSpread -= flFocusAmount;
		}
	}

	return WeaponSpreadMax( flBaseSpread, flBaseMinSpread );
}

inline float WeaponSpreadGetBaseMaxForState( const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	return WeaponSpreadGetEffectiveMax( tuning, bInADS, bSprinting );
}

inline float WeaponSpreadApplyShotKickToBase( float flBaseSpread, float flSpreadAdd, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	const float flBaseMinSpread = WeaponSpreadGetBaseMinForState( tuning, bInADS, bSprinting );
	const float flBaseMaxSpread = WeaponSpreadGetBaseMaxForState( tuning, bInADS, bSprinting );

	flBaseSpread = WeaponSpreadMax( flBaseSpread, flBaseMinSpread );

	// State changes can temporarily leave spread above the state's max.
	// Preserve that value and let focus pull it back down smoothly instead of snapping.
	if( flBaseSpread >= flBaseMaxSpread )
		return flBaseSpread;

	return WeaponSpreadClamp( flBaseSpread + flSpreadAdd, flBaseMinSpread, flBaseMaxSpread );
}

inline float WeaponSpreadGetCurrent( float flBaseSpread, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	return WeaponSpreadMax( flBaseSpread, WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting ) );
}

inline float WeaponSpreadGetBaseForCurrent( float flCurrentSpread, const WeaponSpreadTuning& tuning, bool bInADS, bool bSprinting )
{
	return WeaponSpreadMax( flCurrentSpread, WeaponSpreadGetEffectiveMin( tuning, bInADS, bSprinting ) );
}
